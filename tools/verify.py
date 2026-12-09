#!/usr/bin/env python3
"""Reproducible verification for ShaderWall.

Stages are explicit about what ran. A missing tool reports UNAVAILABLE and never
counts as a pass. Usage:

    verify --quick        incremental static checks and affected functional regressions
    verify --shader NAME  targeted native shader draw/readback on D3D11 and D3D12
    verify --full         all of quick plus isolated functional regression
    verify --release      full regression plus packaging and distribution checks
    verify --audit        complementary analysers: cppcheck, MSVC /analyze
    verify --fix-format   apply clang-format in place, no semantic edits
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent import futures
from pathlib import Path
from verify_workspace import atomic_json, workspace_for, workspace_lock
from verify_dependencies import DependencyCache, trace_paths
from verify_selection import Plan, plan, resolve_shader, snapshot

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
TESTS = ROOT / 'tests'
IMGUI = ROOT / 'third_party' / 'imgui'
# Vendored gettext runtime. Two roots because dp_intl includes its public
# headers by path and its internals by bare name.
INTL = ROOT / 'third_party' / 'dp_intl'
EXCLUDE = ('third_party', 'validation', 'build', '.git')


MSVC_STD = os.environ.get('SHADERWALL_MSVC_STD', '/std:c++23preview')
if MSVC_STD not in ('/std:c++23preview', '/std:c++23'):
    raise ValueError('SHADERWALL_MSVC_STD must select C++23')
CLANG_STD = '/clang:-std=c++23'
CXX = '/EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00'
INCLUDES = ['/I', 'src', '/I', 'third_party\\imgui',
            '/I', 'third_party\\dp_intl\\include', '/I', 'third_party\\dp_intl\\src']
EDITOR_ONLY = '/DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD'
# Subprocess-per-unit stages are limited rather than unbounded: build.cmd already
# documents that a busy desktop can exhaust process creation resources, and every
# cl and clang-tidy instance carries its own header parse in memory.
WORKER_CAP = 16
# Windows caps a command line near 32 KiB, so a batched clang-format call is chunked.
FORMAT_CHUNK = 200

results = []
commands = []


def record(name, status, detail=''):
    results.append({'stage': name, 'status': status, 'detail': detail})
    flag = {'PASS': 'PASS    ', 'FAIL': 'FAIL    ', 'SKIP': 'SKIP    ', 'UNAVAILABLE': 'UNAVAIL '}[status]
    print(f'{flag}{name}' + (f'  {detail}' if detail else ''))


def which(name):
    return shutil.which(name)


def clean_environment():
    """Drop the variables vcvars exports.

    INCLUDE and CL change how clang-cl resolves system headers, which silently
    changes the diagnostic set. The compilation database carries the real flags,
    so analysis must not inherit a second, conflicting configuration.
    """
    drop = {'INCLUDE', 'CL', 'LIB', 'LIBPATH', '_CL_', 'VSCMD_ARG_TGT_ARCH'}
    return {k: v for k, v in os.environ.items() if k.upper() not in drop}


def run(args, cwd=ROOT, timeout=900, encoding=None, env=None):
    started = time.perf_counter()
    try:
        proc = subprocess.run(args, cwd=str(cwd), capture_output=True, text=True,
                              encoding=encoding, errors='replace', timeout=timeout, env=env)
    except (OSError, subprocess.TimeoutExpired) as exc:
        proc = subprocess.CompletedProcess(args, 127, '', str(exc))
    commands.append({'argv': list(map(str, args)), 'cwd': str(cwd),
                     'exit': proc.returncode, 'seconds': time.perf_counter() - started})
    return proc


def git_output(*args):
    proc = run(['git', *args], encoding='utf-8')
    if proc.returncode:
        raise RuntimeError(proc.stderr.strip() or f"git {' '.join(args)} exited {proc.returncode}")
    return proc.stdout


def worker_limit(items):
    """Bounded worker count for the subprocess-per-unit stages."""
    try:
        requested = int(os.environ.get('SHADERWALL_JOBS', '') or 0)
    except ValueError:
        requested = 0
    if requested > 0:
        return max(1, min(requested, len(items) or 1))
    return max(1, min(os.cpu_count() or 1, WORKER_CAP, len(items) or 1))


def parallel_map(items, func):
    """Map func over items on a bounded pool, returning results in input order.

    Order matters: stage output and failure attribution must not depend on which
    subprocess finished first, so completion order is never used.
    """
    items = list(items)
    if not items:
        return []
    if len(items) == 1 or worker_limit(items) == 1:
        return [func(item) for item in items]
    with futures.ThreadPoolExecutor(max_workers=worker_limit(items)) as pool:
        return list(pool.map(func, items))


def tracked_files(suffixes=None, *, include_excluded=False):
    files = [Path(name) for name in git_output('ls-files', '-z').split('\0') if name]
    if suffixes:
        files = [f for f in files if f.suffix.lower() in suffixes]
    return [f for f in files if include_excluded or not any(part in EXCLUDE for part in f.parts)]


def translation_units():
    units = sorted(SRC.glob('*.cpp')) + sorted(TESTS.glob('*.cpp'))
    return [u for u in units if not any(part in EXCLUDE for part in u.parts)]


def git_hygiene():
    bad = []
    try:
        status = git_output('status', '--porcelain').splitlines()
        files = tracked_files(include_excluded=True)
    except RuntimeError as exc:
        record('git-hygiene', 'FAIL', str(exc))
        return False
    for rel in files:
        if rel.suffix.lower() in {'.obj', '.exe', '.res', '.scr', '.pdb', '.ilk', '.lib', '.exp', '.pyc'} or rel.as_posix() == 'build/compile_commands.json':
            bad.append(f'tracked build output: {rel}')
    for rel in files:
        if rel.suffix.lower() not in {'.cpp', '.h', '.py', '.cmd', '.md', '.json'} or any(part in EXCLUDE for part in rel.parts):
            continue
        try:
            text = (ROOT / rel).read_text(encoding='utf-8', errors='replace')
        except OSError:
            continue
        if re.search(r'^(<<<<<<<|>>>>>>>) ', text, re.M):
            bad.append(f'conflict marker: {rel}')
    if not (ROOT / '.gitignore').is_file():
        bad.append('missing .gitignore')
    if not (ROOT / '.editorconfig').is_file():
        bad.append('missing .editorconfig')
    if bad:
        record('git-hygiene', 'FAIL', '; '.join(bad[:5]))
    else:
        record('git-hygiene', 'PASS', f'{len(status)} local changes, no tracked artifacts')
    return not bad


def chunks(items, size):
    for start in range(0, len(items), size):
        yield items[start:start + size]


def formatting(fix=False):
    tool = which('clang-format')
    if not tool:
        record('formatting', 'UNAVAILABLE', 'clang-format not on PATH')
        return False
    try:
        files = tracked_files({'.cpp', '.h'})
    except RuntimeError as exc:
        record('formatting', 'FAIL', str(exc))
        return False
    if not files:
        record('formatting', 'FAIL', 'no tracked C++ sources')
        return False
    # One process for many files: the per-file spawn cost dominated the check.
    if fix:
        failed = []
        for group in chunks(files, FORMAT_CHUNK):
            if run([tool, '-i', *map(str, group)]).returncode != 0:
                failed.extend(str(rel) for rel in group)
        if failed:
            record('formatting', 'FAIL', f'{len(failed)} files could not be formatted, e.g. {failed[0]}')
            return False
        record('formatting', 'PASS', f'formatted {len(files)} files')
        return True
    changed = []
    for group in chunks(files, FORMAT_CHUNK):
        proc = run([tool, '--dry-run', '--Werror', *map(str, group)])
        if proc.returncode == 0:
            continue
        # clang-format echoes whichever separator it was given, so compare both.
        text = (proc.stdout + proc.stderr).replace('\\', '/')
        hits = [rel for rel in group if str(rel).replace('\\', '/') in text]
        # If the diagnostic names no file we still must not read that as clean.
        changed.extend(str(rel) for rel in (hits or group))
    if changed:
        record('formatting', 'FAIL', f'{len(changed)} files differ, e.g. {changed[0]}')
        return False
    record('formatting', 'PASS', f'{len(files)} files already formatted')
    return True


def static_cache(stage, tools, env, use_cache, roots=(), configuration=None):
    # INCLUDE is the authoritative cl search path. clang-cl's implicit search
    # directories are obtained from the matching driver below. Project search
    # directories (including source-relative paths) live under ROOT.
    include_roots = list(roots)
    for key in ('INCLUDE', 'CPATH', 'CPLUS_INCLUDE_PATH', 'C_INCLUDE_PATH'):
        include_roots.extend(p for p in env.get(key, '').split(os.pathsep) if p)
    if any(env.get(k) for k in ('CL', '_CL_', 'CCC_OVERRIDE_OPTIONS', 'CLANG_CONFIG_FILE_SYSTEM_DIR', 'CLANG_CONFIG_FILE_USER_DIR')):
        use_cache = False  # arbitrary implicit flags may change search roots
    return DependencyCache(ROOT, workspace_for(ROOT) / 'driver' / (stage + '-v2.json'),
                           tools=tools, environment=env, include_roots=include_roots,
                           enabled=use_cache, configuration=configuration)


def syntax(use_cache=True):
    cl = which('cl')
    if not cl:
        record('syntax', 'UNAVAILABLE', 'cl.exe not on PATH; run verify.cmd')
        return False
    units = translation_units()
    env = dict(os.environ, VSLANG='1033')  # stable /showIncludes prefix
    cache = static_cache('syntax', [cl], env, use_cache)
    started = time.perf_counter()

    def check(unit):
        args = [cl, '/nologo', '/Zs', '/showIncludes', MSVC_STD] + CXX.split() + INCLUDES
        if unit.name == 'settings_editor.cpp':
            args.append(EDITOR_ONLY)
        args.append(str(unit))
        hit = cache.lookup(unit, args)
        if hit is not None:
            return None, True
        proc = run(args, env=env)
        output = proc.stdout + '\n' + proc.stderr
        if proc.returncode == 0:
            cache.remember(unit, args, trace_paths(output, 'msvc', ROOT),
                           {'exit': 0, 'errors': 0})
            return None, False
        return f'{unit.name}: ' + next((l for l in output.splitlines() if 'error' in l), 'unknown error').strip(), False

    outcomes = parallel_map(units, check)
    cache.save()
    failures = [detail for detail, _ in outcomes if detail]
    hits = sum(hit for _, hit in outcomes)
    if failures:
        record('syntax', 'FAIL', '; '.join(failures[:3]))
        return False
    record('syntax', 'PASS', f'{len(units)} translation units, {hits} cached, {len(units)-hits} checked, {time.perf_counter()-started:.2f}s')
    return True


def compile_database():
    out = workspace_for(ROOT) / 'driver'
    out.mkdir(parents=True, exist_ok=True)
    entries = []
    for unit in translation_units():
        args = ['clang-cl', '/nologo', CLANG_STD] + CXX.split() + ['-I', 'src', '-I', 'third_party/imgui',
                                                          '-I', 'third_party/dp_intl/include', '-I', 'third_party/dp_intl/src']
        if unit.name == 'settings_editor.cpp':
            args.append(EDITOR_ONLY)
        args += ['-c', str(unit)]
        entries.append({'directory': str(ROOT), 'file': str(unit), 'arguments': args})
    path = out / 'compile_commands.json'
    path.write_text(json.dumps(entries, indent=1), encoding='utf-8')
    return path


def clang_search_dirs(clang, env):
    """Ask the matching clang driver for implicit include roots, including
    currently absent search directories. Failure disables result reuse."""
    with tempfile.TemporaryDirectory(prefix='sw-clang-search-') as folder:
        source = Path(folder) / 'probe.cpp'
        source.write_text('', encoding='utf-8')
        proc = run([clang, '/nologo', '/E', '/clang:-v', CLANG_STD, *CXX.split(), *INCLUDES, str(source)], env=env)
    if proc.returncode:
        return None
    paths = []
    active = False
    complete = False
    for line in (proc.stderr + '\n' + proc.stdout).splitlines():
        if line.startswith('ignoring nonexistent directory "') and line.endswith('"'):
            paths.append(line.split('"', 2)[1])
        elif line.startswith('#include <...> search starts here:'):
            active = True
        elif line.strip() == 'End of search list.':
            complete = active
            break
        elif active:
            paths.append(line.strip().removesuffix(' (framework directory)'))
    if not complete or not paths:
        return None
    return [str((ROOT / p).resolve()) for p in paths if p]


def tidy(use_cache=True):
    tool = which('clang-tidy')
    if not tool:
        record('clang-tidy', 'UNAVAILABLE', 'clang-tidy not on PATH')
        return False
    env = clean_environment()
    clang = which('clang-cl')
    roots = None
    version = run([tool, '--version'], env=env)
    # clang-tidy's embedded Clang must agree with the driver used to discover
    # implicit includes. Unknown versions or different installations are
    # checked normally but never receive a cached result.
    if use_cache and clang and Path(clang).resolve().parent == Path(tool).resolve().parent:
        cv = run([clang, '--version'], env=env)
        tidy_version = re.search(r'(?i)version\s+(\d+\.\d+\.\d+)', version.stdout + version.stderr)
        clang_version = re.search(r'(?i)version\s+(\d+\.\d+\.\d+)', cv.stdout + cv.stderr)
        if not version.returncode and not cv.returncode and tidy_version and clang_version and tidy_version[1] == clang_version[1]:
            roots = clang_search_dirs(clang, env)
    db = compile_database()
    units = [u for u in translation_units() if u.parent == SRC] or translation_units()
    try:
        arguments = {Path(e['file']).as_posix(): e['arguments'] for e in json.loads(db.read_text(encoding='utf-8'))}
    except (OSError, ValueError, KeyError):
        arguments = {}
    # Retain vcvars INCLUDE as an extra conservative namespace even though
    # clang-tidy does not inherit that variable in its execution environment.
    extra = [p for p in os.environ.get('INCLUDE', '').split(os.pathsep) if p]
    cache = static_cache('tidy', [tool, clang], env, use_cache and roots is not None,
                         [*(roots or []), *extra], configuration=version.stdout + version.stderr)
    started = time.perf_counter()

    def check(unit):
        base = [tool, '-p', str(db.parent), '--quiet', str(unit)]
        traced = base[:-1] + ['--extra-arg=/clang:-H', '--extra-arg=/clang:-fshow-skipped-includes', base[-1]]
        compile_args = arguments.get(Path(unit).as_posix())
        key_args = [*traced, *(compile_args or [])]
        hit = cache.lookup(unit, key_args) if compile_args else None
        if hit is not None:
            return unit, hit, True
        proc = run(traced if cache.context else base, env=env)
        output = proc.stdout + '\n' + proc.stderr
        trace = trace_paths(output, 'clang', ROOT) if cache.context else None
        # LLVM versions can reject the tracing option. Retry the original
        # analysis only for an explicit unsupported-option diagnostic, and
        # never publish a cache entry from that invocation.
        if proc.returncode and cache.context and re.search(r'(?i)(unknown|unsupported|unrecognized).*(?:fshow-skipped-includes|/clang:-H)', output):
            proc = run(base, env=env)
            output = proc.stdout + '\n' + proc.stderr
            trace = None
        entry = {'exit': proc.returncode,
                 'errors': len(re.findall(r'error:', output)),
                 'warnings': len(re.findall(r'warning:', output)),
                 'first': next((l for l in output.splitlines() if 'error' in l), f'exit {proc.returncode}')}
        if compile_args:
            cache.remember(unit, key_args, trace, entry)
        return unit, entry, False

    outcomes = parallel_map(units, check)
    cache.save()
    failures = notes = hits = 0
    for unit, entry, was_cached in outcomes:
        notes += entry['warnings']
        hits += int(was_cached)
        if entry['errors'] or entry['exit'] != 0:
            failures += 1
            print(f'    {unit.name}: {str(entry["first"]).strip()[:160]}')
        elif entry['warnings']:
            suffix = ' (cached)' if was_cached else ''
            print(f'    {unit.name}: {entry["warnings"]} warning(s) baselined{suffix}')
    if failures:
        record('clang-tidy', 'FAIL', f'{failures} units with errors')
        return False
    record('clang-tidy', 'PASS', f'{len(units)} units, {notes} warnings recorded, {hits} cached, {len(units)-hits} checked, {time.perf_counter()-started:.2f}s')
    return True


def cppcheck():
    tool = which('cppcheck')
    if not tool:
        record('cppcheck', 'UNAVAILABLE', 'cppcheck not on PATH')
        return True
    args = [tool, '--enable=warning,performance,portability', '--inline-suppr', '--quiet',
            '--std=c++23', '--platform=win64', f'-I{ROOT / "src"}', f'-I{ROOT / "third_party" / "imgui"}',
            '--template={file}:{line}: {severity}: {message}']
    args += [str(u) for u in translation_units()]
    proc = run(args, timeout=1800)
    findings = [l for l in (proc.stdout + proc.stderr).splitlines() if ': ' in l and not l.startswith('Checking')]
    if proc.returncode or findings:
        detail = f'{len(findings)} findings, first: {findings[0][:140]}' if findings else (proc.stdout + proc.stderr).strip() or f'exit {proc.returncode}'
        record('cppcheck', 'FAIL', detail)
        return False
    record('cppcheck', 'PASS', f'{len(translation_units())} units')
    return True


def msvc_analyze():
    cl = which('cl')
    if not cl:
        record('msvc-analyze', 'UNAVAILABLE', 'cl.exe not on PATH; run verify.cmd')
        return True
    units = [ROOT / 'src' / 'main.cpp', ROOT / 'src' / 'saver.cpp']

    def check(unit):
        args = [cl, '/nologo', '/analyze', '/W4', '/Zs', MSVC_STD] + CXX.split() + INCLUDES + [str(unit)]
        proc = run(args, timeout=2400)
        text = proc.stdout + proc.stderr
        warnings = [line for line in text.splitlines() if re.search(r'\bwarning C\d+', line)]
        failure = None
        if proc.returncode != 0:
            first = next((l for l in text.splitlines() if 'warning' in l or 'error' in l), 'unknown')
            failure = f'{unit.name}: {first.strip()[:140]}'
        return warnings, failure

    outcomes = parallel_map(units, check)
    warnings = [line for lines, _ in outcomes for line in lines]
    failures = [failure for _, failure in outcomes if failure]
    if failures:
        record('msvc-analyze', 'FAIL', '; '.join(failures))
        return False
    record('msvc-analyze', 'PASS', f'{len(units)} units, {len(warnings)} warnings recorded' + (f'; first: {warnings[0]}' if warnings else ''))
    return True


def sanitizer():
    clang = which('clang-cl')
    if not clang:
        record('asan', 'UNAVAILABLE', 'clang-cl not on PATH')
        return True
    with tempfile.TemporaryDirectory(prefix='sw-asan-') as probe:
        src = Path(probe) / 'probe.cpp'
        src.write_text('int main(){return 0;}\n', encoding='utf-8')
        proc = run([clang, '/nologo', CLANG_STD, '/MTd', '-fsanitize=address', str(src), f'/Fe:{Path(probe) / "probe.exe"}'], cwd=probe)
    if proc.returncode != 0:
        record('asan', 'SKIP', 'clang-cl cannot link an ASan binary in this environment')
        return True
    record('asan', 'SKIP', 'toolchain supports ASan; project objects are MSVC-built so tests need a separate tree')
    return True


def build_and_tests(release=False, cold=False, selection=None):
    zig = which('zig')
    if not zig:
        candidate = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'WinGet' / 'Links' / 'zig.exe'
        if candidate.is_file():
            zig = str(candidate)
    affected = selection is not None and not selection.full
    stage = 'release-gate' if release else 'affected-gate' if affected else 'functional-gate'
    if not zig:
        record(stage, 'UNAVAILABLE', 'zig.exe not found; install Zig or add it to PATH')
        return False
    # Never sweep other invocations' directories. Both successful and failed
    # runs retain their logs, including the gate's granular timing report.
    staging = Path(tempfile.mkdtemp(prefix='sw-verify-'))
    out = staging / 'gate'
    workspace = os.environ.get('SHADERWALL_GATE_WORKSPACE') or str(workspace_for(ROOT))
    flags = ['--scope', 'release' if release else 'quick' if affected else 'functional']
    if affected:
        for group in selection.groups:
            flags.extend(('--group', group))
    if selection is not None:
        for shader in selection.shaders:
            flags.extend(('--shader', shader))
    if cold:
        flags.append('--cold')
    gate = run([sys.executable, str(ROOT / 'tools' / 'release_gate.py'), *flags,
                '--workspace', workspace, '--out', str(out)], timeout=3600)
    ok = gate.returncode == 0
    detail = f'output {out}'
    if not ok:
        lines = (gate.stdout + gate.stderr).strip().splitlines()
        detail += '; ' + (lines[-1][:160] if lines else f'exit {gate.returncode}')
    record(stage, 'PASS' if ok else 'FAIL', detail)
    return ok


# swutf8::bytes/path/generic/widen return an owned std::string, so .c_str() on
# the result is only valid until the end of the full expression. A pointer taken
# from a temporary and stored in a const char* member or handed to a callback
# that runs later is a use-after-free no compiler diagnoses, and it cost one
# silent defect during the C++23 migration. Requiring a named local removes the
# whole class, so the rule is mechanical rather than reviewed per site.
SWUTF8_TEMPORARY = re.compile(r'swutf8::(?:bytes|path|generic|widen)\([^\n;]*?\)\.c_str\(\)')


def string_lifetime():
    offenders = []
    for path in [*SRC.rglob('*.h'), *SRC.rglob('*.cpp'), *TESTS.rglob('*.cpp')]:
        try:
            text = path.read_text(encoding='utf-8', errors='replace')
        except OSError:
            continue
        for number, line in enumerate(text.splitlines(), 1):
            if SWUTF8_TEMPORARY.search(line):
                offenders.append(f'{path.relative_to(ROOT).as_posix()}:{number}')
    if offenders:
        record('string-lifetime', 'FAIL', 'pointer into a swutf8 temporary; use a named local: ' + '; '.join(offenders[:3]))
        return False
    record('string-lifetime', 'PASS', 'no pointer taken from a swutf8 temporary')
    return True


UI_DIR = SRC / 'ui'
# The portable layer may include only its own headers, Dear ImGui and the
# standard library. Anything else means product knowledge leaked into it.
UI_ALLOWED = {'imgui.h', 'imgui_internal.h', 'misc/cpp/imgui_stdlib.h', 'imgui_stdlib.h'}
INCLUDE_RE = re.compile(r'^\s*#\s*include\s+[<"]([^>"]+)[>"]', re.M)


def ui_boundary():
    """Static proof that src/ui holds no ShaderWall header, directly or transitively.

    This is a structural check, not a portability test: it cannot show the layer
    is pleasant to adopt, only that a second host would not inherit the product.
    """
    if not UI_DIR.is_dir():
        record('ui-boundary', 'SKIP', 'no portable UI directory')
        return True
    search = [UI_DIR, SRC, ROOT / 'third_party' / 'imgui']
    failures = []

    def resolve(name, origin):
        if name in UI_ALLOWED or not ('/' in name or '\\' in name or name.endswith('.h')):
            return None
        candidates = []
        if name.startswith('../'):
            candidates.append((origin.parent / name).resolve())
        else:
            candidates.extend((base / name).resolve() for base in search)
        for candidate in candidates:
            if candidate.is_file():
                return candidate
        return None

    for start in sorted(UI_DIR.glob('*.h')):
        stack = [(start, start.name)]
        seen = {start}
        while stack:
            path, chain = stack.pop()
            try:
                text = path.read_text(encoding='utf-8', errors='replace')
            except OSError:
                continue
            for name in INCLUDE_RE.findall(text):
                target = resolve(name, path)
                if target is None:
                    continue
                try:
                    target.relative_to(UI_DIR)
                    inside = True
                except ValueError:
                    inside = False
                if not inside:
                    failures.append(f'{chain} -> {name}')
                    continue
                if target in seen:
                    continue
                seen.add(target)
                stack.append((target, chain + ' -> ' + name))
    if failures:
        record('ui-boundary', 'FAIL', '; '.join(failures[:3]))
        return False
    record('ui-boundary', 'PASS', f'{len(list(UI_DIR.glob("*.h")))} headers, no product header reached')
    return True


def main():
    # A separate driver lock protects compile_commands.json and static caches.
    # release_gate.py owns the independent source/build workspace lock.
    try:
        with workspace_lock(workspace_for(ROOT) / 'driver'):
            return main_locked()
    except RuntimeError as exc:
        print(f'Verification: {exc}', file=sys.stderr)
        return 1


def main_locked():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--quick', action='store_true')
    group.add_argument('--shader', metavar='NAME', help='render a native bundled ID or filename on both backends')
    group.add_argument('--full', action='store_true')
    group.add_argument('--release', action='store_true')
    group.add_argument('--audit', action='store_true')
    group.add_argument('--fix-format', action='store_true')
    parser.add_argument('--json', type=Path, help='write a machine readable report')
    parser.add_argument('--all', action='store_true', help='ignore static-analysis result caches')
    parser.add_argument('--cold', action='store_true', help='bypass static caches and clear isolated Zig caches')
    args = parser.parse_args()

    results.clear()
    commands.clear()
    started = time.perf_counter()

    def timed(check):
        first = len(results)
        stamp = time.perf_counter()
        ok = check()
        elapsed = time.perf_counter() - stamp
        for item in results[first:]:
            item['seconds'] = elapsed
        return ok

    baseline_path = workspace_for(ROOT) / 'driver' / 'functional-baseline.json'
    if args.fix_format:
        ok = timed(lambda: formatting(fix=True))
    elif args.shader:
        ok = timed(git_hygiene)
        if ok:
            try:
                shader = resolve_shader(ROOT, args.shader)
            except (OSError, ValueError, KeyError, TypeError) as exc:
                record('shader-selection', 'FAIL', str(exc))
                ok = False
            else:
                record('shader-selection', 'PASS', shader + ' (native FXC/DXC, SDR offscreen)')
                ok = timed(lambda: build_and_tests(cold=args.cold, selection=Plan(False, ('shader',), (shader,), 'Explicit shader')))
    elif args.quick or args.full or args.release:
        before = snapshot(ROOT)
        try:
            previous = json.loads(baseline_path.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            previous = None
        affected = plan(ROOT, previous, before)
        selection = affected if args.quick else Plan(True, shaders=affected.shaders, reason='Explicit full functional scope')
        record('affected-selection', 'PASS', selection.reason + ('; full suite' if selection.full else '; ' + ', '.join(selection.groups)))
        checks = [timed(check) for check in (git_hygiene, formatting,
                  lambda: syntax(use_cache=not (args.all or args.cold)), ui_boundary,
                  string_lifetime, lambda: tidy(use_cache=not (args.all or args.cold)))]
        ok = all(checks)
        if ok:
            ok = timed(lambda: build_and_tests(release=args.release, cold=args.cold, selection=selection))
            if ok and before is not None:
                # Baselines advance only after the selected runtime tests pass,
                # and never when another process/editor changed the input tree.
                after = snapshot(ROOT)
                if before != after:
                    record('source-stability', 'FAIL', 'Inputs changed during verification; rerun on stable sources')
                    ok = False
                else:
                    atomic_json(baseline_path, before)
        else:
            record('release-gate' if args.release else 'functional-gate', 'SKIP', 'static verification did not pass')
    else:
        ok = all([timed(check) for check in (git_hygiene, cppcheck, msvc_analyze, sanitizer)])

    report = {'schema': 2, 'scope': next(k for k in ('quick', 'shader', 'full', 'release', 'audit', 'fix_format') if getattr(args, k)),
              'cold': args.cold, 'seconds': time.perf_counter() - started,
              'results': results, 'commands': commands}
    report_path = Path(tempfile.mkdtemp(prefix='sw-verify-report-')) / 'verify.json'
    atomic_json(report_path, report)
    print(f'Timing report: {report_path}')
    if args.json:
        atomic_json(args.json, report)
    failed = [r for r in results if r['status'] == 'FAIL']
    unavailable = [r for r in results if r['status'] == 'UNAVAILABLE']
    print()
    skipped = [r for r in results if r['status'] == 'SKIP']
    status = 'FAIL' if failed else 'INCOMPLETE' if not ok or unavailable or skipped else 'PASS'
    print(f'{status}  {len(results)} stages, {len(failed)} failed, {len(unavailable)} unavailable, {len(skipped)} skipped')
    if unavailable:
        print('      unavailable: ' + ', '.join(r['stage'] for r in unavailable))
    return 1 if failed or not ok else 0


if __name__ == '__main__':
    sys.exit(main())

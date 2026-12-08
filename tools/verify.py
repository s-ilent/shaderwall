#!/usr/bin/env python3
"""Reproducible verification for ShaderWall.

Stages are explicit about what ran. A missing tool reports UNAVAILABLE and never
counts as a pass. Usage:

    verify --quick        git hygiene, formatting, syntax, UI boundary, tidy on src
    verify --full         all of quick plus full build, validators and the gate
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

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
TESTS = ROOT / 'tests'
IMGUI = ROOT / 'third_party' / 'imgui'
# Vendored gettext runtime. Two roots because dp_intl includes its public
# headers by path and its internals by bare name.
INTL = ROOT / 'third_party' / 'dp_intl'
EXCLUDE = ('third_party', 'validation', 'build', '.git')


def gate_workspace():
    """A release-gate workspace private to this working tree.

    The gate owns a persistent build tree that it clears on each run. Every
    checkout of this repository shares %TEMP%, so one fixed directory lets a run
    in another worktree delete or hold open the source tree of a run here. Key
    the directory by the tree's own path; SHADERWALL_GATE_WORKSPACE still
    overrides for a caller that wants one specific workspace.
    """
    key = hashlib.sha256(str(ROOT).casefold().encode('utf-8')).hexdigest()[:12]
    return Path(tempfile.gettempdir()) / ('shaderwall-gate-' + key)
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
CACHE_PATH = ROOT / 'build' / 'verify-cache.json'
CACHE_SCHEMA = 1

results = []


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
    try:
        return subprocess.run(args, cwd=str(cwd), capture_output=True, text=True,
                              encoding=encoding, errors='replace', timeout=timeout, env=env)
    except (OSError, subprocess.TimeoutExpired) as exc:
        return subprocess.CompletedProcess(args, 127, '', str(exc))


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


def syntax():
    cl = which('cl')
    if not cl:
        record('syntax', 'UNAVAILABLE', 'cl.exe not on PATH; run verify.cmd')
        return False
    units = translation_units()

    def check(unit):
        # /Zs is syntax only, so concurrent cl instances write no objects and
        # cannot clobber each other.
        args = [cl, '/nologo', '/Zs', MSVC_STD] + CXX.split() + INCLUDES
        if unit.name == 'settings_editor.cpp':
            args.append(EDITOR_ONLY)
        args.append(str(unit))
        proc = run(args)
        if proc.returncode == 0:
            return None
        return f'{unit.name}: ' + next((l for l in (proc.stdout + proc.stderr).splitlines() if 'error' in l), 'unknown error').strip()

    failures = [detail for detail in parallel_map(units, check) if detail]
    if failures:
        record('syntax', 'FAIL', '; '.join(failures[:3]))
        return False
    record('syntax', 'PASS', f'{len(units)} translation units')
    return True


def compile_database():
    out = ROOT / 'build'
    out.mkdir(exist_ok=True)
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


def header_digest():
    """One digest over everything a tidy result depends on besides its own TU.

    Hashing the whole header set rather than the transitive includes
    over-invalidates after any header edit, but it can never reuse a result
    computed against headers the unit no longer sees.
    """
    digest = hashlib.sha256()
    # Recursive: the portable component layer lives in src/ui/, and a
    # non-recursive glob would silently drop it from the cache key.
    files = sorted({*SRC.rglob('*.h'), ROOT / 'zig-shim.h', ROOT / '.clang-tidy',
                    *IMGUI.glob('*.h'), *IMGUI.glob('backends/*.h'), *IMGUI.glob('misc/cpp/*.h'),
                    *INTL.rglob('*.h')})
    for path in files:
        digest.update(str(path).encode())
        try:
            digest.update(path.read_bytes())
        except OSError:
            digest.update(b'\0unreadable\0')
    return digest.hexdigest()


def tidy_key(unit, compile_args, common, tool_version=''):
    digest = hashlib.sha256()
    digest.update(f'schema {CACHE_SCHEMA}\0{tool_version}\0{common}\0'.encode())
    digest.update(json.dumps(compile_args).encode())
    digest.update(Path(unit).name.encode())
    try:
        digest.update(Path(unit).read_bytes())
    except OSError:
        digest.update(b'\0unreadable\0')
    return digest.hexdigest()


def load_tidy_cache():
    try:
        data = json.loads(CACHE_PATH.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}
    entries = data.get('tidy') if isinstance(data, dict) else None
    return entries if isinstance(entries, dict) else {}


def store_tidy_cache(entries):
    try:
        CACHE_PATH.parent.mkdir(parents=True, exist_ok=True)
        CACHE_PATH.write_text(json.dumps({'schema': CACHE_SCHEMA, 'tidy': entries}, indent=1), encoding='utf-8')
    except OSError:
        # A cache that cannot be written costs time, never correctness.
        pass


def tidy(use_cache=True):
    tool = which('clang-tidy')
    if not tool:
        record('clang-tidy', 'UNAVAILABLE', 'clang-tidy not on PATH')
        return False
    version = (run([tool, '--version']).stdout or '').strip()
    db = compile_database()
    units = [u for u in translation_units() if u.parent == SRC] or translation_units()
    try:
        arguments = {Path(e['file']).as_posix(): e['arguments'] for e in json.loads(db.read_text(encoding='utf-8'))}
    except (OSError, ValueError, KeyError):
        arguments = {}
    cached = load_tidy_cache() if use_cache else {}
    common = header_digest()
    started = time.time()

    def check(unit):
        compile_args = arguments.get(Path(unit).as_posix()) or [str(unit)]
        key = tidy_key(unit, compile_args, common, version)
        hit = cached.get(key)
        if isinstance(hit, dict) and 'warnings' in hit and 'errors' in hit:
            return unit, key, hit, True
        proc = run([tool, '-p', str(db.parent), '--quiet', str(unit)], env=clean_environment())
        text = proc.stdout + proc.stderr
        entry = {'exit': proc.returncode,
                 'errors': len(re.findall(r'error:', text)),
                 'warnings': len(re.findall(r'warning:', text)),
                 'first': next((l for l in text.splitlines() if 'error' in l), text.strip() or f'exit {proc.returncode}')}
        return unit, key, entry, False

    outcomes = parallel_map(units, check)
    failures = 0
    notes = 0
    hits = 0
    fresh = {}
    for unit, key, entry, was_cached in outcomes:
        notes += entry['warnings']
        hits += 1 if was_cached else 0
        if entry['errors'] or entry.get('exit', 0) != 0:
            failures += 1
            print(f'    {unit.name}: {str(entry["first"]).strip()[:160]}')
        elif entry['warnings']:
            suffix = ' (cached)' if was_cached else ''
            print(f'    {unit.name}: {entry["warnings"]} warning(s) baselined{suffix}')
        # Only a clean unit is recorded: a cached pass must never hide a live failure.
        if not entry['errors'] and entry.get('exit', 0) == 0:
            fresh[key] = {'warnings': entry['warnings'], 'errors': 0}
    if use_cache:
        store_tidy_cache(fresh)
    if failures:
        record('clang-tidy', 'FAIL', f'{failures} units with errors')
        return False
    detail = f'{len(units)} units, {notes} warnings recorded, {time.time()-started:.0f}s'
    if hits:
        detail += f', {hits} cached'
    record('clang-tidy', 'PASS', detail)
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


def build_and_tests():
    # The gate builds with Zig now, so the toolchain that matters is Zig, not MSVC.
    zig = which('zig')
    if not zig:
        candidate = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'WinGet' / 'Links' / 'zig.exe'
        if candidate.is_file():
            zig = str(candidate)
    if not zig:
        record('release-gate', 'UNAVAILABLE', 'zig.exe not found; install Zig or add it to PATH')
        return False
    # The isolated gate builds all binaries itself. Do not also build in the working tree.
    prune_gate_staging()
    staging = Path(tempfile.mkdtemp(prefix='sw-verify-'))
    out = staging / 'gate'
    ok = False
    try:
        # --workspace precedes --out so the report directory stays the final argument.
        # The gate workspace is keyed by working tree: every checkout of this
        # repository shares %TEMP%, and a shared workspace lets one tree's run
        # clear or hold open the source directory another is building in. An
        # explicit SHADERWALL_GATE_WORKSPACE still wins.
        gate = run([sys.executable, str(ROOT / 'tools' / 'release_gate.py'),
                    '--workspace', os.environ.get('SHADERWALL_GATE_WORKSPACE', str(gate_workspace())),
                    '--out', str(out)], timeout=3600)
        ok = gate.returncode == 0
        detail = f'output {out}'
        if not ok:
            lines = (gate.stdout + gate.stderr).strip().splitlines()
            detail += '; ' + (lines[-1][:160] if lines else f'exit {gate.returncode}')
    finally:
        # A passing run leaves nothing behind; a failing one keeps its logs for inspection.
        if ok:
            shutil.rmtree(staging, ignore_errors=True)
            detail = 'isolated build and validators passed'
    record('release-gate', 'PASS' if ok else 'FAIL', detail)
    return ok


def prune_gate_staging(keep=1):
    """Remove stale gate staging trees, keeping the newest few.

    A failed run deliberately retains its ``sw-verify-*`` tree for inspection,
    but without a sweep every failure left a full extracted distribution in the
    system temp directory. The newest ``keep`` trees survive so the failure a
    user is looking at is still available.
    """
    staging_root = Path(tempfile.gettempdir())
    try:
        candidates = sorted((p for p in staging_root.glob('sw-verify-*') if p.is_dir()),
                            key=lambda p: p.stat().st_mtime, reverse=True)
    except OSError:
        return
    for stale in candidates[keep:]:
        shutil.rmtree(stale, ignore_errors=True)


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
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--quick', action='store_true')
    group.add_argument('--full', action='store_true')
    group.add_argument('--audit', action='store_true')
    group.add_argument('--fix-format', action='store_true')
    parser.add_argument('--json', type=Path, help='write a machine readable report')
    parser.add_argument('--all', action='store_true', help='ignore the tidy result cache')
    args = parser.parse_args()

    results.clear()
    if args.fix_format:
        ok = formatting(fix=True)
    elif args.quick or args.full:
        checks = [git_hygiene(), formatting(), syntax(), ui_boundary(), string_lifetime(), tidy(use_cache=not args.all)]
        ok = all(checks)
        if args.full:
            if ok:
                ok = build_and_tests()
            else:
                record('release-gate', 'SKIP', 'quick verification did not pass')
    else:
        ok = all([git_hygiene(), cppcheck(), msvc_analyze(), sanitizer()])

    if args.json:
        args.json.write_text(json.dumps({'results': results}, indent=1), encoding='utf-8')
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

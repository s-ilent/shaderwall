#!/usr/bin/env python3
"""Reproducible verification for ShaderWall.

Stages are explicit about what ran. A missing tool reports UNAVAILABLE and never
counts as a pass. Usage:

    verify --quick        git hygiene, formatting, syntax, tidy on src
    verify --full         all of quick plus full build, validators and the gate
    verify --audit        complementary analysers: cppcheck, MSVC /analyze
    verify --fix-format   apply clang-format in place, no semantic edits
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
TESTS = ROOT / 'tests'
EXCLUDE = ('third_party', 'validation', 'build', '.git')
CXX = '/std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00'
INCLUDES = ['/I', 'src', '/I', 'third_party\\imgui']
EDITOR_ONLY = '/DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD'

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
    if fix:
        failed = [str(rel) for rel in files if run([tool, '-i', str(rel)]).returncode != 0]
        if failed:
            record('formatting', 'FAIL', f'{len(failed)} files could not be formatted, e.g. {failed[0]}')
            return False
        record('formatting', 'PASS', f'formatted {len(files)} files')
        return True
    changed = []
    for rel in files:
        proc = run([tool, '--dry-run', '--Werror', str(rel)])
        if proc.returncode != 0:
            changed.append(str(rel))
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
    failures = []
    units = translation_units()
    for unit in units:
        args = [cl, '/nologo', '/Zs'] + CXX.split() + INCLUDES
        if unit.name == 'settings_editor.cpp':
            args.append(EDITOR_ONLY)
        args.append(str(unit))
        proc = run(args)
        if proc.returncode != 0:
            first = next((l for l in (proc.stdout + proc.stderr).splitlines() if 'error' in l), 'unknown error')
            failures.append(f'{unit.name}: {first.strip()}')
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
        args = ['clang-cl', '/nologo'] + CXX.split() + ['-I', 'src', '-I', 'third_party/imgui']
        if unit.name == 'settings_editor.cpp':
            args.append(EDITOR_ONLY)
        args += ['-c', str(unit)]
        entries.append({'directory': str(ROOT), 'file': str(unit), 'arguments': args})
    path = out / 'compile_commands.json'
    path.write_text(json.dumps(entries, indent=1), encoding='utf-8')
    return path


def tidy():
    tool = which('clang-tidy')
    if not tool:
        record('clang-tidy', 'UNAVAILABLE', 'clang-tidy not on PATH')
        return False
    db = compile_database()
    units = [u for u in translation_units() if u.parent == SRC] or translation_units()
    failures = 0
    notes = 0
    started = time.time()
    for unit in units:
        proc = run([tool, '-p', str(db.parent), '--quiet', str(unit)], env=clean_environment())
        text = proc.stdout + proc.stderr
        errors = len(re.findall(r'error:', text))
        warns = len(re.findall(r'warning:', text))
        notes += warns
        if proc.returncode != 0 or errors:
            failures += 1
            first = next((l for l in text.splitlines() if 'error' in l), text.strip() or f'exit {proc.returncode}')
            print(f'    {unit.name}: {first.strip()[:160]}')
        elif warns:
            print(f'    {unit.name}: {warns} warning(s) baselined')
    if failures:
        record('clang-tidy', 'FAIL', f'{failures} units with errors')
        return False
    record('clang-tidy', 'PASS', f'{len(units)} units, {notes} warnings recorded, {time.time()-started:.0f}s')
    return True


def cppcheck():
    tool = which('cppcheck')
    if not tool:
        record('cppcheck', 'UNAVAILABLE', 'cppcheck not on PATH')
        return True
    args = [tool, '--enable=warning,performance,portability', '--inline-suppr', '--quiet',
            '--std=c++17', '--platform=win64', f'-I{ROOT / "src"}', f'-I{ROOT / "third_party" / "imgui"}',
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
    failures = []
    warnings = []
    for unit in units:
        args = [cl, '/nologo', '/analyze', '/W4', '/Zs'] + CXX.split() + INCLUDES + [str(unit)]
        proc = run(args, timeout=2400)
        warnings.extend(line for line in (proc.stdout + proc.stderr).splitlines() if re.search(r'\bwarning C\d+', line))
        if proc.returncode != 0:
            first = next((l for l in (proc.stdout + proc.stderr).splitlines() if 'warning' in l or 'error' in l), 'unknown')
            failures.append(f'{unit.name}: {first.strip()[:140]}')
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
        proc = run([clang, '/nologo', '/std:c++17', '/MTd', '-fsanitize=address', str(src), f'/Fe:{Path(probe) / "probe.exe"}'], cwd=probe)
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
    staging = Path(tempfile.mkdtemp(prefix='sw-verify-'))
    out = staging / 'gate'
    ok = False
    try:
        gate = run([sys.executable, str(ROOT / 'tools' / 'release_gate.py'), '--out', str(out)], timeout=3600)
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


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--quick', action='store_true')
    group.add_argument('--full', action='store_true')
    group.add_argument('--audit', action='store_true')
    group.add_argument('--fix-format', action='store_true')
    parser.add_argument('--json', type=Path, help='write a machine readable report')
    args = parser.parse_args()

    results.clear()
    if args.fix_format:
        ok = formatting(fix=True)
    elif args.quick or args.full:
        checks = [git_hygiene(), formatting(), syntax(), tidy()]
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

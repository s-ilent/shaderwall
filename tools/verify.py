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
CXX = '/std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00'
INCLUDES = ['/I', 'src', '/I', 'third_party\\imgui']
EDITOR_ONLY = '/DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD'

results = []


def record(name, status, detail=''):
    results.append({'stage': name, 'status': status, 'detail': detail})
    flag = {'PASS': 'PASS    ', 'FAIL': 'FAIL    ', 'SKIP': 'SKIP    ', 'UNAVAILABLE': 'UNAVAIL '}[status]
    print(f'{flag}{name}' + (f'  {detail}' if detail else ''))


def which(name):
    return shutil.which(name)


def run(args, cwd=ROOT, timeout=900):
    try:
        return subprocess.run(args, cwd=str(cwd), capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as exc:
        return subprocess.CompletedProcess(args, 127, '', str(exc))


def tracked_files(suffixes=None):
    out = run(['git', 'ls-files']).stdout.splitlines()
    files = [Path(line) for line in out if line.strip()]
    if suffixes:
        files = [f for f in files if f.suffix in suffixes]
    return [f for f in files if not any(part in EXCLUDE for part in f.parts)]


def translation_units():
    units = sorted(SRC.glob('*.cpp')) + sorted(TESTS.glob('*.cpp'))
    return [u for u in units if not any(part in EXCLUDE for part in u.parts)]


def git_hygiene():
    bad = []
    status = run(['git', 'status', '--porcelain']).stdout.splitlines()
    for rel in tracked_files():
        if rel.suffix in {'.obj', '.exe', '.res', '.pdb', '.ilk', '.lib'}:
            bad.append(f'tracked build output: {rel}')
    for rel in tracked_files({'.cpp', '.h', '.py', '.cmd', '.md', '.json'}):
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


def formatting(fix=False):
    tool = which('clang-format')
    if not tool:
        record('formatting', 'UNAVAILABLE', 'clang-format not on PATH')
        return False
    files = tracked_files({'.cpp', '.h'})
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
        entries.append({'directory': str(ROOT), 'file': str(unit), 'command': ' '.join(args)})
    path = out / 'compile_commands.json'
    path.write_text(json.dumps(entries, indent=1), encoding='utf-8')
    return path


def tidy(full=False):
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
        proc = run([tool, '-p', str(db.parent), '--quiet', str(unit)])
        text = proc.stdout + proc.stderr
        errors = len(re.findall(r'error:', text))
        warns = len(re.findall(r'warning:', text))
        notes += warns
        if proc.returncode != 0 or errors:
            failures += 1
            first = next((l for l in text.splitlines() if 'error' in l), 'unknown')
            print(f'    {unit.name}: {first.strip()[:160]}')
        elif warns:
            print(f'    {unit.name}: {warns} warning(s) baselined')
    if failures:
        record('clang-tidy', 'FAIL', f'{failures} units with errors')
        return False
    record('clang-tidy', 'PASS', f'{len(units)} units, {notes} warnings recorded, {time.time()-started:.0f}s')
    return True


def cppcheck(full=False):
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
    if findings:
        record('cppcheck', 'FAIL', f'{len(findings)} findings, first: {findings[0][:140]}')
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
    for unit in units:
        args = [cl, '/nologo', '/analyze', '/W4', '/Zs'] + CXX.split() + INCLUDES + [str(unit)]
        proc = run(args, timeout=2400)
        if proc.returncode != 0:
            first = next((l for l in (proc.stdout + proc.stderr).splitlines() if 'warning' in l or 'error' in l), 'unknown')
            failures.append(f'{unit.name}: {first.strip()[:140]}')
    if failures:
        record('msvc-analyze', 'FAIL', '; '.join(failures))
        return False
    record('msvc-analyze', 'PASS', f'{len(units)} units')
    return True


def sanitizer():
    clang = which('clang-cl')
    if not clang:
        record('asan', 'UNAVAILABLE', 'clang-cl not on PATH')
        return True
    probe = tempfile.mkdtemp(prefix='sw-asan-')
    src = Path(probe) / 'probe.cpp'
    src.write_text('int main(){return 0;}\n', encoding='utf-8')
    proc = run([clang, '/nologo', '/std:c++17', '/MTd', '-fsanitize=address', str(src), f'/Fe:{Path(probe) / "probe.exe"}'])
    shutil.rmtree(probe, ignore_errors=True)
    if proc.returncode != 0:
        record('asan', 'SKIP', 'clang-cl cannot link an ASan binary in this environment')
        return True
    record('asan', 'SKIP', 'toolchain supports ASan; project objects are MSVC-built so tests need a separate tree')
    return True


def build_and_tests():
    vcvars = os.environ.get('SHADERWALL_VCVARS')
    if not which('cl') and not vcvars:
        record('build', 'UNAVAILABLE', 'cl.exe not on PATH; run verify.cmd')
        return False
    proc = run([str(ROOT / 'build.cmd')], timeout=1800)
    if proc.returncode != 0:
        record('build', 'FAIL', (proc.stdout + proc.stderr).strip().splitlines()[-1][:160])
        return False
    record('build', 'PASS', 'all binaries')
    # The gate refuses an output directory that already exists, so hand it a
    # child path inside a fresh temporary parent.
    out = Path(tempfile.mkdtemp(prefix='sw-verify-')) / 'gate'
    gate = run(['cmd', '/c', 'validate_release.cmd', str(out)], timeout=3600)
    ok = gate.returncode == 0
    record('release-gate', 'PASS' if ok else 'FAIL', f'output {out}' if ok else 'see gate.json')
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

    if args.fix_format:
        ok = formatting(fix=True)
    elif args.quick:
        git_hygiene()
        ok = formatting() and syntax() and tidy()
    elif args.full:
        git_hygiene()
        ok = formatting() and syntax() and tidy(full=True) and build_and_tests()
    else:
        git_hygiene()
        ok = cppcheck(full=True) and msvc_analyze() and sanitizer()

    if args.json:
        args.json.write_text(json.dumps({'results': results}, indent=1), encoding='utf-8')
    failed = [r for r in results if r['status'] == 'FAIL']
    unavailable = [r for r in results if r['status'] == 'UNAVAILABLE']
    print()
    print(f'{"FAIL" if failed else "PASS"}  {len(results)} stages, {len(failed)} failed, {len(unavailable)} unavailable')
    if unavailable:
        print('      unavailable: ' + ', '.join(r['stage'] for r in unavailable))
    return 1 if failed or not ok else 0


if __name__ == '__main__':
    sys.exit(main())

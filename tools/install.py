#!/usr/bin/env python3
"""Stage the built products into a versioned install directory.

A running instance holds its own copy, so the next build never has to replace a
file in use. current.txt names the newest install for run.cmd.
"""
import pathlib
import shutil
import sys
from datetime import datetime

ROOT = pathlib.Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build' / 'bin'
TARGET_ROOT = pathlib.Path.home() / 'AppData' / 'Local' / 'ShaderWall' / 'app'
KEEP = 5


def version():
    text = (ROOT / 'src' / 'version.h').read_text(encoding='utf-8')
    for line in text.splitlines():
        if 'SW_VERSION_LABEL' in line and '"' in line:
            return line.split('"')[1]
    return 'unknown'


def main():
    if not (BUILD / 'ShaderWall.exe').is_file():
        print('install: no build products in build\\bin; run build.cmd first')
        return 1
    TARGET_ROOT.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now().strftime('%Y%m%d-%H%M%S')
    target = TARGET_ROOT / f'{version()}-{stamp}'
    shutil.copytree(BUILD, target)
    (TARGET_ROOT / 'current.txt').write_text(str(target), encoding='utf-8')

    installs = sorted((p for p in TARGET_ROOT.iterdir() if p.is_dir()), reverse=True)
    for old in installs[KEEP:]:
        shutil.rmtree(old, ignore_errors=True)

    print(f'install: {target}')
    print(f'install: {len(installs[:KEEP])} kept, current.txt updated')
    return 0


if __name__ == '__main__':
    sys.exit(main())

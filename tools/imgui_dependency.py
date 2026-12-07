#!/usr/bin/env python3
"""Explicit, pinned Dear ImGui source acquisition. No downloads during build."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
URL = 'https://github.com/ocornut/imgui.git'
COMMIT = '6d910d5487d11ca567b61c7824b0c78c569d62f0'
VERSION = '1.92.5'
FILES = ('LICENSE.txt', 'imconfig.h', 'imgui.h', 'imgui_internal.h', 'imgui.cpp',
         'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp', 'imstb_rectpack.h',
         'imstb_textedit.h', 'imstb_truetype.h', 'backends/imgui_impl_win32.cpp',
         'backends/imgui_impl_win32.h', 'backends/imgui_impl_dx11.cpp',
         'backends/imgui_impl_dx11.h', 'backends/imgui_impl_dx12.cpp',
         'backends/imgui_impl_dx12.h', 'misc/cpp/imgui_stdlib.cpp', 'misc/cpp/imgui_stdlib.h')


def digest(p):
    if p.is_symlink() or not p.is_file():
        raise ValueError('Missing or invalid ImGui file: ' + str(p))
    return hashlib.sha256(p.read_bytes()).hexdigest()


def manifest(path):
    return {'commit': COMMIT, 'version': VERSION, 'files': {f: digest(path / f) for f in FILES}}


def verify(path):
    recorded = json.loads((path / 'manifest.json').read_text(encoding='utf-8'))
    if recorded != manifest(path):
        raise ValueError('ImGui dependency manifest mismatch; fetch the pinned dependency again in a clean directory')
    if not re.search(r'^#define\s+IMGUI_VERSION\s+"1\.92\.5"\s*$', (path / 'imgui.h').read_text(encoding='utf-8'), re.M):
        raise ValueError('Unexpected ImGui version header')
    return recorded


def fetch(path):
    if path.exists():
        return verify(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='imgui-fetch-', dir=path.parent) as temp:
        checkout = Path(temp) / 'repo'
        checkout.mkdir()
        def git(*args):
            return subprocess.check_output(['git', '-C', str(checkout), *args], text=True, timeout=180).strip()
        git('init'); git('remote', 'add', 'origin', URL)
        git('fetch', '--depth=1', 'origin', COMMIT)
        if git('rev-parse', 'FETCH_HEAD') != COMMIT:
            raise ValueError('Unexpected ImGui Git commit')
        output = Path(temp) / 'sources'; output.mkdir()
        # Read git blobs rather than working-tree copies (no autocrlf dependence).
        for name in FILES:
            p = output / name; p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(subprocess.check_output(['git', '-C', str(checkout), 'show', COMMIT + ':' + name], timeout=30))
        (output / 'manifest.json').write_text(json.dumps(manifest(output), indent=2)+'\n', encoding='utf-8')
        recorded = verify(output)
        output.rename(path)
        return recorded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('fetch', 'verify'))
    parser.add_argument('--path', type=Path, default=ROOT / 'third_party' / 'imgui')
    args = parser.parse_args()
    try:
        if args.command == 'fetch': fetch(args.path)
        else: verify(args.path)
        print('Dear ImGui', VERSION, COMMIT, 'verified against local source manifest')
        return 0
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        print('ImGui dependency:', exc)
        return 1

if __name__ == '__main__':
    raise SystemExit(main())

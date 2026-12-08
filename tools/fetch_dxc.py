#!/usr/bin/env python3
"""Explicit build-time provisioning of the pinned official x64 DXC archive."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import urllib.request
import zipfile

TAG = 'v1.9.2602'
NAME = 'dxc_2026_02_20.zip'
SHA = 'a1e89031421cf3c1fca6627766ab3020ca4f962ac7e2caa7fab2b33a8436151e'
URL = f'https://github.com/microsoft/DirectXShaderCompiler/releases/download/{TAG}/{NAME}'
ROOT = Path(__file__).resolve().parents[1]

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()

def provision(archive, target):
    if digest(archive) != SHA:
        raise ValueError('DXC archive SHA-256 mismatch; nothing installed')
    if target.exists():
        raise FileExistsError(f'{target} already exists; remove only after reviewing its provenance')
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        out = Path(tmp) / 'dxc'
        out.mkdir()
        with zipfile.ZipFile(archive) as z:
            names = z.namelist()
            # Explicit allowlist; never extract arbitrary archive paths.
            files = ['bin/x64/dxcompiler.dll', 'bin/x64/dxil.dll']
            headers = [n for n in names if n.startswith('inc/') and n.count('/') == 1 and n.endswith('.h')]
            if 'inc/dxcapi.h' not in headers:
                raise ValueError('Missing DXC API header')
            notices = [n for n in names if '/' not in n and any(word in n.lower() for word in ('license', 'licence', 'notice'))]
            if not notices:
                raise ValueError('Missing redistribution notices')
            for n in files + headers + notices:
                dest = out / n
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(n) as src, dest.open('wb') as dst:
                    shutil.copyfileobj(src, dst)
        with (out / 'DXC-NOTICES.txt').open('wb') as combined:
            for n in notices:
                combined.write(('\n===== ' + n + ' =====\n').encode('utf-8'))
                combined.write((out / n).read_bytes())
                combined.write(b'\n')
        hashes = {p.relative_to(out).as_posix(): digest(p) for p in sorted(out.rglob('*')) if p.is_file()}
        (out / 'manifest.json').write_text(json.dumps({'tag': TAG, 'archive_sha256': SHA, 'files': hashes}, indent=2) + '\n', encoding='utf-8')
        out.rename(target)

def verify(target):
    manifest = json.loads((target / 'manifest.json').read_text(encoding='utf-8'))
    if manifest['tag'] != TAG or manifest['archive_sha256'] != SHA:
        raise ValueError('Unexpected DXC manifest identity')
    required = {'bin/x64/dxcompiler.dll', 'bin/x64/dxil.dll', 'inc/dxcapi.h', 'DXC-NOTICES.txt'}
    if not required <= set(manifest['files']):
        raise ValueError('Incomplete DXC manifest')
    for name, expected in manifest['files'].items():
        path = (target / name).resolve()
        if target.resolve() not in path.parents or digest(path) != expected:
            raise ValueError(f'DXC file hash mismatch: {name}')
    print(f'Verified {TAG} extracted files against provisioning manifest')

def main():
    ap = argparse.ArgumentParser()
    group = ap.add_mutually_exclusive_group(required=True)
    group.add_argument('--archive', type=Path)
    group.add_argument('--download', action='store_true')
    group.add_argument('--verify', action='store_true')
    args = ap.parse_args()
    target = ROOT / 'third_party' / 'dxc'
    if args.verify:
        verify(target)
        return
    if args.archive:
        provision(args.archive, target)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / NAME
            with urllib.request.urlopen(URL, timeout=60) as response, archive.open('wb') as f:
                shutil.copyfileobj(response, f)
            provision(archive, target)
    print(f'Provisioned {TAG} at {target}')

if __name__ == '__main__':
    main()

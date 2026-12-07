#!/usr/bin/env python3
"""Build or verify an opt-in D3D12 candidate ZIP from a verified D3D11 rollback ZIP.

No installation, registry writes, network access, or changes to release_pack.py.
Run from the repository after the final deployment integration and native build.
"""
import argparse
import hashlib
import json
from pathlib import Path
import stat
import sys
import tempfile
import zipfile

# These names are the existing experimental targets, not new builds.
BACKENDS = {
    'd3d12-dxbc': {'ShaderWall.exe': 'ShaderWallD3D12.exe',
                   'ShaderWall.scr': 'ShaderWallD3D12.scr',
                   'ShaderWallSettings.exe': 'ShaderWallSettingsNative12.exe'},
    'd3d12-dxil': {'ShaderWall.exe': 'ShaderWallD3D12DXC.exe',
                   'ShaderWall.scr': 'ShaderWallD3D12DXC.scr',
                   'ShaderWallSettings.exe': 'ShaderWallSettingsNative12DXC.exe'},
}
DXC_FILES = {'dxcompiler.dll', 'dxil.dll', 'DXC-NOTICES.txt', 'DXC-manifest.json'}
SCHEMA = 'shaderwall-d3d12-candidate-1'
MAX_FILE = 64 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
MAX_ENTRIES = 128


def sha(data):
    return hashlib.sha256(data).hexdigest()


def file_sha(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def safe_name(name):
    # Windows extraction must reject alternate streams, device names and aliases.
    parts = name.split('/')
    reserved = {'CON', 'PRN', 'AUX', 'NUL', 'CONIN$', 'CONOUT$'} | {f'{p}{i}' for p in ('COM', 'LPT') for i in range(1, 10)}
    return bool(parts and all(p and p not in ('.', '..') and not p.endswith(('.', ' '))
        and not any(c in p for c in '\\:<>"|?*') and not any(ord(c) < 32 for c in p)
        and p.split('.')[0].upper() not in reserved for p in parts))


def read_zip(path):
    with zipfile.ZipFile(path) as z:
        entries = z.infolist()
        names = [i.filename for i in entries]
        if (len(entries) > MAX_ENTRIES or len({n.casefold() for n in names}) != len(names)
                or not all(safe_name(n) for n in names)):
            raise ValueError('Unsafe or duplicate ZIP paths')
        if (sum(i.file_size for i in entries) > MAX_TOTAL or any(i.file_size <= 0 or i.file_size > MAX_FILE
                or i.is_dir() or stat.S_ISLNK(i.external_attr >> 16) for i in entries)):
            raise ValueError('ZIP file size/type limit')
        roots = {n.split('/')[0] for n in names}
        if len(roots) != 1 or any('/' not in n for n in names):
            raise ValueError('Expected one named ZIP root')
        root = roots.pop()
        files = {n[len(root)+1:]: z.read(n) for n in names}
    if 'manifest.json' not in files:
        raise ValueError('Missing manifest')
    meta = json.loads(files.pop('manifest.json'))
    return root, files, meta


def base_payload(path):
    import release_pack as rp
    before = file_sha(path)
    meta = rp.verify(path)
    root, files, raw_meta = read_zip(path)
    if file_sha(path) != before or meta != raw_meta:
        raise ValueError('Rollback ZIP changed during verification')
    if meta.get('schema') != 2 or meta.get('variant') != 'runtime':
        raise ValueError('Expected current schema-2 D3D11 runtime rollback ZIP')
    if any(n in files for n in DXC_FILES):
        raise ValueError('Rollback package must not contain DXC')
    return root, files, meta, before


def read_build(path):
    if path.is_symlink() or not path.is_file() or not 0 < path.stat().st_size <= MAX_FILE:
        raise ValueError(f'Missing or invalid build product: {path}')
    return path.read_bytes()


def verify_dxc(files, archive):
    import fetch_dxc as fd
    if archive is None or fd.digest(archive) != fd.SHA:
        raise ValueError('DXIL candidate needs the original pinned DXC ZIP with matching SHA-256')
    # Compare to the actual upstream archive, not only a self-authored manifest.
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        notices = [n for n in names if '/' not in n and any(w in n.lower() for w in ('license', 'licence', 'notice'))]
        if not notices:
            raise ValueError('Pinned archive has no redistribution notices')
        expected = {n: z.read('bin/x64/' + n) for n in ('dxcompiler.dll', 'dxil.dll')}
        expected['DXC-NOTICES.txt'] = b''.join(('\n===== ' + n + ' =====\n').encode('utf-8') + z.read(n) + b'\n' for n in notices)
    manifest = json.loads(files['DXC-manifest.json'])
    if manifest.get('tag') != fd.TAG or manifest.get('archive_sha256') != fd.SHA:
        raise ValueError('DXC manifest identity mismatch')
    for n, raw in expected.items():
        key = 'bin/x64/' + n if n.endswith('.dll') else n
        if raw != files[n] or manifest.get('files', {}).get(key) != sha(raw):
            raise ValueError('DXC payload differs from pinned archive: ' + n)
    return {'tag': fd.TAG, 'archive_sha256': fd.SHA}


def candidate_meta(base_root, base_files, base, base_hash, files, backend, archive):
    import release_pack as rp
    if backend not in BACKENDS:
        raise ValueError('Unknown backend')
    extras = DXC_FILES if backend == 'd3d12-dxil' else set()
    if set(files) != set(base_files) | extras:
        raise ValueError('Candidate payload differs from exact allowlist')
    changed = set(BACKENDS[backend])
    for n in base_files:
        if n not in changed and files[n] != base_files[n]:
            raise ValueError('Unexpected change from rollback payload: ' + n)
        if n in changed and files[n] == base_files[n]:
            raise ValueError('Candidate contains unchanged D3D11 product: ' + n)
    pe = {n: rp.pe_info(files[n], subsystem) for n, subsystem in rp.EXES.items()}
    for n in changed:
        if 'd3d12.dll' not in pe[n]['normal_imports']:
            raise ValueError('Candidate product lacks D3D12 import: ' + n)
    # Check no mandatory DXC DLL import: runtime uses explicit sibling loading.
    if any({'dxcompiler.dll', 'dxil.dll'} & set(info['normal_imports']) for info in pe.values()):
        raise ValueError('Unexpected mandatory DXC DLL import')
    dxc = verify_dxc(files, archive) if extras else None
    if len(files) + 1 > MAX_ENTRIES or any(not safe_name(n) or not 0 < len(b) <= MAX_FILE for n, b in files.items()):
        raise ValueError('Candidate file size/path limit')
    return {'schema': SCHEMA, 'status': 'candidate-unverified', 'backend': backend,
            'version': base['version'], 'root': base_root + '-' + backend + '-candidate',
            'rollback_sha256': base_hash, 'rollback_root': base_root, 'dxc': dxc, 'pe': pe,
            'files': {n: {'bytes': len(b), 'sha256': sha(b)} for n, b in sorted(files.items())}}


def write_zip(path, root, files, meta, validate=None):
    raw = (json.dumps(meta, sort_keys=True, indent=2) + '\n').encode('utf-8')
    if sum(map(len, files.values())) + len(raw) > MAX_TOTAL:
        raise ValueError('Candidate ZIP uncompressed limit')
    if path.exists():
        raise FileExistsError('Refusing to overwrite candidate: ' + str(path))
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        temp = Path(tmp) / 'candidate.zip'
        with zipfile.ZipFile(temp, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for n, data in sorted({**files, 'manifest.json': raw}.items()):
                zi = zipfile.ZipInfo(root + '/' + n, (1980, 1, 1, 0, 0, 0))
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.create_system = 3
                zi.external_attr = (stat.S_IFREG | 0o644) << 16
                z.writestr(zi, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
        if validate is not None:
            validate(temp)
        # Exclusive publication: never replace an existing release file.
        import os
        os.link(temp, path)


def create(base, build, backend, out, archive=None):
    root, original, meta, base_hash = base_payload(base)
    files = dict(original)
    for target, source in BACKENDS[backend].items():
        files[target] = read_build(build / source)
    if backend == 'd3d12-dxil':
        for name in DXC_FILES:
            files[name] = read_build(build / name)
    candidate = candidate_meta(root, original, meta, base_hash, files, backend, archive)
    write_zip(out, candidate['root'], files, candidate, lambda temp: verify(base, temp, archive))
    return candidate


def verify(base, candidate, archive=None):
    root, original, meta, base_hash = base_payload(base)
    actual_root, files, actual = read_zip(candidate)
    expected = candidate_meta(root, original, meta, base_hash, files, actual.get('backend'), archive)
    if actual != expected or actual_root != expected['root']:
        raise ValueError('Candidate manifest mismatch')
    return expected


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest='command', required=True)
    c = sub.add_parser('create')
    c.add_argument('--base', required=True, type=Path)
    c.add_argument('--build', required=True, type=Path)
    c.add_argument('--backend', required=True, choices=BACKENDS)
    c.add_argument('--out', required=True, type=Path)
    c.add_argument('--dxc-archive', type=Path)
    v = sub.add_parser('verify')
    v.add_argument('--base', required=True, type=Path)
    v.add_argument('--candidate', required=True, type=Path)
    v.add_argument('--dxc-archive', type=Path)
    a = p.parse_args()
    try:
        m = create(a.base, a.build, a.backend, a.out, a.dxc_archive) if a.command == 'create' else verify(a.base, a.candidate, a.dxc_archive)
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as e:
        print(f'Candidate rejected: {e}', file=sys.stderr)
        return 1
    print(json.dumps({'status': m['status'], 'backend': m['backend'], 'root': m['root'], 'rollback_sha256': m['rollback_sha256']}, indent=2))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())

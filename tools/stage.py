#!/usr/bin/env python3
"""Stage a runnable ShaderWall tree for packaging or local use.

Copies existing build products and source assets into
dist/ShaderWall-<version>-win-x64[-import]/. No downloads or code signing.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

import release_pack as rp
from dxc_distribution import DXC_FILES, check_dxc_bundle


def copy(source, target):
    if not source.is_file():
        raise ValueError(f'Missing file: {source}')
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def stage(variant, build, out):
    version = rp.version(rp.ROOT)
    suffix = '-import' if variant == 'import' else ''
    name = f'ShaderWall-{version}-win-x64{suffix}'
    target = out / name
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)

    for exe in rp.EXES:
        copy(build / exe, target / exe)
    for notice in rp.NOTICES:
        copy(build / notice, target / notice)
    # The pinned HLSL compiler travels with the product, so neither the runtime
    # nor the import tooling needs fxc.exe or an installed Windows SDK.
    copy(build / rp.COMPILER_DLL, target / rp.COMPILER_DLL)
    dxc = {n: (build / n).read_bytes() for n in DXC_FILES if (build / n).is_file()}
    for filename in sorted(check_dxc_bundle(dxc)):
        copy(build / filename, target / filename)
    for doc in rp.DOCS:
        copy(rp.ROOT / doc, target / doc)

    shader_dir = rp.ROOT / 'shaders'
    # The runtime ships shader source, never compiled packages: a bundled graph is
    # a .swg that the engine compiles locally on first use. The import variant also
    # carries the GLSL/JSON importer inputs.
    allowed = (('.hlsl', '.swg', '.glsl', '.json') if variant == 'import'
               else ('.hlsl', '.swg'))
    for source in sorted(shader_dir.iterdir()):
        if source.is_file() and source.name not in rp.TEST_SHADERS and source.suffix.lower() in allowed:
            copy(source, target / 'shaders' / source.name)
    # The catalogue describes the bundled set, so the stage follows it rather
    # than a hard-coded pair of default shader files.
    copy(rp.ROOT / rp.CATALOG_SOURCE, target / rp.CATALOG)
    copy(rp.ROOT / rp.HISTORY_SOURCE, target / rp.HISTORY)
    # Catalogues ship compiled from the authoritative PO sources. A .mo left in
    # the tree is never trusted, because it may not match its source.
    sources = sorted((rp.ROOT / 'locales').glob('*.po'))
    if sources:
        msgfmt = shutil.which('msgfmt')
        if not msgfmt:
            raise ValueError('locales contains PO sources but msgfmt is not installed')
        catalogues = target / 'locales'
        catalogues.mkdir(parents=True, exist_ok=True)
        for po in sources:
            compiled = catalogues / (po.stem + '.mo')
            proc = subprocess.run([msgfmt, '--check', '--check-format', '-o', str(compiled), str(po)],
                                  capture_output=True, text=True)
            if proc.returncode != 0:
                raise ValueError(f'msgfmt rejected {po.name}: {(proc.stderr or proc.stdout).strip()}')
    catalog = rp.read_catalog(rp.ROOT / rp.CATALOG_SOURCE)
    for required in catalog['files']:
        if not (target / 'shaders' / required).is_file():
            raise ValueError(f'Missing default shader: shaders/{required}')

    if variant == 'import':
        for tool in rp.TOOLS:
            copy(rp.ROOT / tool, target / tool)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--variant', choices=('runtime', 'import'), default='runtime')
    parser.add_argument('--build', type=Path, default=rp.ROOT / 'build' / 'bin')
    parser.add_argument('--out', type=Path, default=rp.ROOT / 'dist')
    args = parser.parse_args()
    try:
        target = stage(args.variant, args.build, args.out)
    except (OSError, ValueError) as exc:
        print(f'Stage: {exc}', file=sys.stderr)
        return 1
    print(target)
    return 0


if __name__ == '__main__':
    sys.exit(main())

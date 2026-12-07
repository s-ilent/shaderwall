#!/usr/bin/env python3
"""Keep the committed .mo test fixtures in step with their .po sources.

The release gate must run without GNU gettext installed, so the compiled
catalogues live in tests/locale beside their .po sources. That makes them a
checked-in derived asset, and a derived asset can drift. This script regenerates
each one with the standard msgfmt and compares bytes.

    python tools/locale_fixtures.py check     compare (default)
    python tools/locale_fixtures.py regen     rewrite the committed .mo files

Without msgfmt, check reports SKIP and exits 0: it never claims the fixtures are
current when it could not reproduce them. Product translations are a separate
workflow, in tools/locale_catalogs.py.
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / 'tests' / 'locale'


def catalogues():
    return sorted(FIXTURES.glob('*.po'))


def compile_one(msgfmt, po, out):
    proc = subprocess.run([msgfmt, '--check', '--check-format', '-o', str(out), str(po)],
                          capture_output=True, text=True)
    return proc


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', nargs='?', choices=('check', 'regen'), default='check')
    parser.add_argument('--msgfmt', default='msgfmt')
    args = parser.parse_args()
    msgfmt = shutil.which(args.msgfmt)
    if not msgfmt:
        print('SKIP: msgfmt is not installed; the committed fixtures were not regenerated.')
        return 0
    sources = catalogues()
    if not sources:
        print('SKIP: no fixtures under tests/locale.')
        return 0
    drift = []
    with tempfile.TemporaryDirectory(prefix='sw-locale-fixtures-') as temp:
        for po in sources:
            out = Path(temp) / (po.stem + '.mo')
            proc = compile_one(msgfmt, po, out)
            if proc.returncode != 0:
                print(f'FAIL: {po.name} does not compile: {(proc.stderr or proc.stdout).strip()}')
                return 1
            target = FIXTURES / (po.stem + '.mo')
            if args.command == 'regen':
                shutil.copyfile(out, target)
                print(f'wrote {target.relative_to(ROOT).as_posix()}')
                continue
            if not target.is_file():
                drift.append(f'{target.name} is missing')
                continue
            if target.read_bytes() != out.read_bytes():
                drift.append(f'{target.name} does not match {po.name}')
    if drift:
        print('FAIL: ' + '; '.join(drift) + '. Run python tools/locale_fixtures.py regen.')
        return 1
    if args.command == 'check':
        print(f'PASS: {len(sources)} catalogue fixtures match their sources')
    return 0


if __name__ == '__main__':
    sys.exit(main())

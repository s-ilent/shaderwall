#!/usr/bin/env python3
"""Run standard GNU gettext tools; no application-specific PO/MO parser.

Usage after copying into the ShaderWall repository:
  python tools/locale_catalogs.py extract
  python tools/locale_catalogs.py compile --out build/locales
  python tools/locale_catalogs.py merge

Merge writes PO files only when requested explicitly. Compile requires an
explicit staging directory; generated MO files are not committed.

Catalogue sources carry no '#: file:line' location comments. A location changes
whenever unrelated code moves, so it turns every edit into template churn and
makes review diffs unreadable. extract suppresses them and strips any the tool
still emits, merge strips what it would carry over, and verify rejects them.
"""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
KEYWORDS = ('gettext:1', 'tr:1', 'trc:1c,2', 'trn:2,3', 'trcn:1c,3,4', 'label:1', 'labelc:1c,2',
            'format:1', 'nformat:2,3', 'fl:1', 'tl:1', 'tl_id:1')
# GNU gettext validates std::format placeholders itself, but only for messages it
# has flagged. msgfmt --check-format then rejects a translation that renames, drops
# or retypes an argument, so no second placeholder checker is needed here.
FORMAT_FLAGS = ('format:1:c++-format', 'nformat:2:c++-format', 'nformat:3:c++-format')
TAG = re.compile(r'[a-z]{2,3}(?:-[A-Z][a-z]{3})?(?:-(?:[A-Z]{2}|[0-9]{3}))?\Z')
LOCATION = re.compile(rb'^#:')


def strip_locations(path):
    """Drop '#: file:line' comments from a PO or POT source in place.

    Operates on bytes so the file keeps its encoding and its line endings.
    """
    data = path.read_bytes()
    kept = b''.join(line for line in data.splitlines(keepends=True) if not LOCATION.match(line))
    if kept != data:
        path.write_bytes(kept)


def location_comments(path):
    """Return the 1-based line numbers of location comments in one source."""
    return [number for number, line in enumerate(path.read_bytes().splitlines(), 1)
            if LOCATION.match(line)]


def check_no_locations(folder):
    """Fail on any location comment in a catalogue source or the template.

    Locations are churn, not context: the source text and its translator
    comments already say what a message means, and a line number is stale as
    soon as anything above it moves.
    """
    offenders = []
    for path in sorted(folder.glob('*.po')) + sorted(folder.glob('*.pot')):
        lines = location_comments(path)
        if lines:
            offenders.append(f'{path.name}:{lines[0]}')
    if offenders:
        print('FAIL: location comments are not allowed in catalogue sources ('
              + ', '.join(offenders) + '); run extract or merge again', file=sys.stderr)
        return 1
    return 0


def prime(args):
    """Run the native string generator inside this repository."""
    subprocess.run([sys.executable, str(ROOT / "tools" / "native_strings.py"), *args], cwd=ROOT, check=True)


def run(args):
    print('+', subprocess.list2cmdline([str(a) for a in args]), flush=True)
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True)


def catalogues(folder):
    for po in sorted(folder.glob('*.po')):
        if not TAG.fullmatch(po.stem) or po.stem == 'en':
            raise ValueError(f'Invalid catalogue filename: {po.name}')
        yield po


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('extract', 'merge', 'compile', 'verify'))
    parser.add_argument('--out', type=Path)
    parser.add_argument('--xgettext', default='xgettext')
    parser.add_argument('--msgmerge', default='msgmerge')
    parser.add_argument('--msgfmt', default='msgfmt')
    args = parser.parse_args()
    folder = ROOT / 'locales'
    pot = folder / 'shaderwall.pot'
    if args.command == 'extract':
        folder.mkdir(exist_ok=True)
        # Native surfaces are plain Win32 and cannot call the adapter, so their
        # msgids are emitted as gettext() calls for the extractor alone. Without
        # this the tray and the screensaver would never appear in a catalogue.
        fragment = ROOT / 'build' / 'locale-extract' / 'native_strings.cpp'
        prime(['--mode', 'pot', '--out', fragment])
        paths = sorted(p.relative_to(ROOT).as_posix() for p in (ROOT / 'src').rglob('*') if p.suffix in ('.h', '.cpp'))
        paths.append(fragment.relative_to(ROOT).as_posix())
        run([args.xgettext, '--language=C++', '--from-code=UTF-8', '--keyword=', '--no-location',
             '--add-comments=TRANSLATORS:',
             '--package-name=ShaderWall', '--copyright-holder=ShaderWall contributors',
             '--force-po', '--output', pot] + [f'--keyword={k}' for k in KEYWORDS]
            + [f'--flag={f}' for f in FORMAT_FLAGS] + paths)
        strip_locations(pot)
    elif args.command == 'merge':
        if not pot.is_file(): parser.error('Run extract first')
        for po in catalogues(folder):
            run([args.msgmerge, '--update', '--backup=none', po, pot])
            strip_locations(po)
    elif args.command == 'verify':
        if check_no_locations(folder):
            return 1
        # A release that ships translations must not pass this by being unable to
        # check them. Missing gettext with no catalogues is fine. Missing gettext
        # with catalogues is a failure, never a skip.
        files = list(catalogues(folder))
        if not files:
            print('SKIP: no product catalogues present, nothing to compile')
            return 0
        if not shutil.which(args.msgfmt):
            print(f'FAIL: {len(files)} catalogue source(s) present but msgfmt is not installed', file=sys.stderr)
            return 1
        with tempfile.TemporaryDirectory(prefix='sw-locale-verify-') as temp:
            for po in files:
                run([args.msgfmt, '--check', '--check-format', '-o', Path(temp) / (po.stem + '.mo'), po])
        print(f'PASS: {len(files)} catalogue source(s) compile and pass msgfmt validation')
    else:
        if args.out is None: parser.error('compile requires --out')
        out = args.out.resolve()
        out.mkdir(parents=True, exist_ok=True)
        files = list(catalogues(folder))
        if not files: parser.error('No product translations found (test fixtures are separate)')
        for po in files:
            run([args.msgfmt, '--check', '--check-format', '-o', out / (po.stem + '.mo'), po])


if __name__ == '__main__':
    # The exit code is the gate: validate_locale.cmd only sees a failure if
    # main()'s return value reaches the shell.
    sys.exit(main())

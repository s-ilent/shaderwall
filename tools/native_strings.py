#!/usr/bin/env python3
"""Build the native Win32 string table from the official gettext catalogues.

The resident renderer and the screensaver must not link the gettext runtime, so
their text is compiled into the binaries as Win32 STRINGTABLE resources. This tool
is the only place that turns a catalogue into that table.

The authoritative input is the .po source rather than a checked-in .mo: every
translation is compiled with msgfmt in check mode into scratch space before it is
read, so a stale or hand-edited catalogue cannot reach a binary. A missing msgfmt
is fatal only when there is a catalogue to compile.

Each row in src/native_strings.h carries a message id, which is the gettext key,
and the English text, which is the runtime fallback when a catalogue has no
translation for that id.
"""
import argparse
import gettext
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ROW = re.compile(r'X\(\s*(IDS_[A-Z0-9_]+)\s*,\s*([0-9]+)\s*,\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\)')
# A tag compiles to one STRINGTABLE per LANGUAGE pair. Windows derives the LANGID
# from the same locale, so the runtime maps a BCP 47 tag back with
# LocaleNameToLCID, and a tag with aliases must answer under each of them.
LANGUAGES = {
    'en': (0x0409,),
    'de': (0x0407,),
    'fr': (0x040C,),
    'es': (0x0C0A,),
    'it': (0x0410,),
    'ja': (0x0411,),
    'ko': (0x0412,),
    'ru': (0x0419,),
    'pl': (0x0415,),
    'nl': (0x0413,),
    'pt-BR': (0x0416,),
    'pt-PT': (0x0816,),
    'tr': (0x041F,),
    'uk': (0x0422,),
    # Windows maps the script-only tags differently from the regional ones:
    # zh-Hant is 0x0C04 (Hong Kong) while zh-TW is 0x0404 and zh-MO is 0x1404, and
    # zh-SG is 0x1004 for Simplified. A catalogue is reachable from every tag a
    # user could store, so it is emitted under each of those LANGIDs.
    'zh-Hans': (0x0804, 0x1004),
    'zh-Hant': (0x0404, 0x0C04, 0x1404),
}


def fail(message):
    print('native-strings: ' + message, file=sys.stderr)
    raise SystemExit(1)


def unescape(text):
    out, i = [], 0
    while i < len(text):
        if text[i] == '\\' and i + 1 < len(text):
            out.append({'n': '\n', 't': '\t', '"': '"', '\\': '\\'}.get(text[i + 1], text[i + 1]))
            i += 2
            continue
        out.append(text[i])
        i += 1
    return ''.join(out)


def escape(text):
    if '\r' in text:
        fail('a native string contains a carriage return')
    return text.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\t', '\\t')


def read_rows(header):
    text = Path(header).read_text(encoding='utf-8')
    rows, ids, names, keys = [], set(), set(), set()
    for name, value, key, raw in ROW.findall(text):
        number = int(value)
        if not 1 <= number <= 0xFFFF:
            fail(f'{name} has id {number}, outside the STRINGTABLE range')
        if number in ids:
            fail(f'id {number} is declared twice')
        if name in names:
            fail(f'{name} is declared twice')
        if key in keys:
            fail(f'message id {key} is declared twice')
        english = unescape(raw)
        if not english.strip():
            fail(f'{name} has no English text')
        ids.add(number)
        names.add(name)
        keys.add(key)
        rows.append((name, number, key, english))
    if not rows:
        fail('no rows found in ' + str(header))
    return rows


def check_language_table():
    """Two tags sharing a LANGID would overwrite each other's block."""
    seen = {}
    for tag, lcids in LANGUAGES.items():
        for lcid in lcids:
            if lcid in seen and seen[lcid] != tag:
                fail(f'{tag} and {seen[lcid]} both map to 0x{lcid:04X}; a language would silently replace another')
            if lcid in seen:
                fail(f'{tag} lists 0x{lcid:04X} twice')
            seen[lcid] = tag
    return seen


def language_pair(lcid):
    return lcid & 0x3FF, (lcid >> 10) & 0x3F


def compile_catalogue(msgfmt, po, out):
    proc = subprocess.run([msgfmt, '--check', '--check-format', '-o', str(out), str(po)],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        fail(f'{po.name} failed msgfmt validation: {(proc.stderr or proc.stdout).strip()}')


def build_blocks(rows, catalogues, msgfmt):
    """Return (blocks, report) with English first and one block per .po source."""
    check_language_table()
    blocks = [('en', lcid, [(number, english) for _, number, _, english in rows]) for lcid in LANGUAGES['en']]
    report = []
    sources = sorted(catalogues.glob('*.po')) if catalogues and catalogues.is_dir() else []
    if not sources:
        return blocks, report
    if not msgfmt:
        fail('locales contains .po sources but msgfmt is not installed; '
             'translated builds must compile and validate their catalogues')
    with tempfile.TemporaryDirectory(prefix='sw-native-strings-') as temp:
        for po in sources:
            tag = po.stem
            if tag not in LANGUAGES:
                fail(f'{po.name}: no LANGUAGE mapping for tag {tag!r}; add it to LANGUAGES')
            compiled = Path(temp) / (tag + '.mo')
            compile_catalogue(msgfmt, po, compiled)
            with compiled.open('rb') as handle:
                table = gettext.GNUTranslations(handle)
            entries, missing = [], 0
            for _, number, key, english in rows:
                translated = table.gettext(key)
                if not translated or translated == key:
                    missing += 1
                    entries.append((number, english))
                else:
                    entries.append((number, translated))
            for lcid in LANGUAGES[tag]:
                blocks.append((tag, lcid, entries))
            report.append((tag, missing))
    return blocks, report


def render_rc(blocks, rows):
    lines = ['// Generated by tools/native_strings.py from src/native_strings.h and locales/.',
             '// Do not edit: the ids are stable and the text comes from the catalogues.',
             '#pragma code_page(65001)',
             '']
    for tag, lcid, entries in blocks:
        primary, sub = language_pair(lcid)
        lines.append(f'// {tag}')
        lines.append(f'LANGUAGE 0x{primary:02X},0x{sub:02X}')
        lines.append('STRINGTABLE')
        lines.append('BEGIN')
        for number, text in entries:
            lines.append(f'  {number}, "{escape(text)}"')
        lines.append('END')
        lines.append('')
    return '\n'.join(lines)


def render_pot(rows):
    lines = ['// Generated by tools/native_strings.py for xgettext only.',
             '// Native surfaces are plain Win32, so their msgids are listed here',
             '// instead of at a call site the adapter keywords can see.',
             '#define gettext(x) x',
             'static const char* const swNativeMsgids[] = {']
    for _, _, key, _ in rows:
        lines.append('    gettext("' + escape(key) + '"),')
    lines.append('};')
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--mode', choices=('rc', 'pot', 'check'), default='rc')
    parser.add_argument('--header', type=Path, default=ROOT / 'src' / 'native_strings.h')
    parser.add_argument('--catalogues', type=Path, default=ROOT / 'locales')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--msgfmt', default='msgfmt')
    args = parser.parse_args()
    rows = read_rows(args.header)
    if args.mode == 'check':
        check_language_table()
        print(f'native-strings: {len(rows)} ids, all unique, all with English text, '
              f'{len(LANGUAGES)} language tags with distinct LANGIDs')
        return 0
    if args.out is None:
        fail('--out is required')
    if args.mode == 'pot':
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(render_pot(rows), encoding='utf-8')
        return 0
    blocks, report = build_blocks(rows, args.catalogues, shutil.which(args.msgfmt))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(render_rc(blocks, rows), encoding='utf-8')
    summary = ', '.join(f'{tag}: {len(blocks[0][2]) - missing}/{len(blocks[0][2])}' for tag, missing in report)
    print(f'native-strings: {len(rows)} ids, {len(blocks)} language blocks'
          + (f' ({summary} translated)' if summary else ' (English only)'), file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())

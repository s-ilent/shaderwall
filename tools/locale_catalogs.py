#!/usr/bin/env python3
"""Run standard GNU gettext tools; no application-specific PO/MO parser.

Usage after copying into the ShaderWall repository:
  python tools/locale_catalogs.py extract
  python tools/locale_catalogs.py compile --out build/locales
  python tools/locale_catalogs.py merge

Merge writes PO files only when requested explicitly. Compile requires an
explicit staging directory; generated MO files are not committed.

Catalogue sources are canonical: no '#: file:line' location comments, the
template header is ShaderWall's own metadata rather than xgettext's placeholder
text, and messages are unique and in gettext key order. A location changes
whenever unrelated code moves, so it turns every edit into template churn.
extract and merge rewrite the touched files into that form and verify rejects a
source that is not in it.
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
            'format:1', 'nformat:2,4', 'fl:1', 'tl:1', 'tl_id:1', 'N_:1', 'tri:1')
# No --flag=c++-format: the key is an ID and carries no placeholders. The
# placeholder contract is checked against the English reference instead.
TAG = re.compile(r'[a-z]{2,3}(?:-[A-Z][a-z]{3})?(?:-(?:[A-Z]{2}|[0-9]{3}))?\Z')
LOCATION = re.compile(rb'^#:')
# A message key from the ID migration: lowercase words joined by dots.
ID_SHAPE = re.compile(r'^[a-z0-9-]+(?:\.[a-z0-9-]+)+$')
# Copy smells, from the UI review guide: a marketing verb or a decorative
# emoji says nothing about what the control does.
MARKETING = re.compile(r'\b(?:elevate|supercharge|unleash|streamline|empower|seamless|'
                       r'intuitive|cutting-edge|next-generation|revolutioni[sz]e)\b', re.I)
EMOJI = re.compile('[\U0001F000-\U0001FAFF\u2600-\u26FF\u2700-\u27BF\uFE0F]')
CREATION_DATE = re.compile(r'^"POT-Creation-Date: (.*?)\\n"$', re.M)
# tri("id", "English") keeps the English in code as the runtime fallback. The
# template must carry it as a comment, or a translator sees only an ID.
ID_CALL = re.compile(r'\b(?:tl_id|tri|tl|fl|label|format)\(\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"')
# The count comes first, so the ID and the English pair are read separately.
NFORMAT_CALL = re.compile(r'\bnformat\(\s*[^,]+,\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"')
# Native surfaces keep their English in the row table rather than at a call site.
NATIVE_ROW = re.compile(r'X\(\s*IDS_[A-Z0-9_]+\s*,\s*[0-9]+\s*,\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\)')
CPP_ESCAPES = {'n': '\n', 't': '\t', '"': '"', '\\': '\\'}
# The template is a project file, not a scratch pad: it names the project, the
# place to report a bad string and the encoding, and it carries no per-language
# fields. msginit/msgmerge add Language, Plural-Forms and the translator fields
# to each .po, so repeating their placeholders here is noise.
POT_COMMENTS = (
    '# ShaderWall translation template.',
    '# Copyright (C) 2026 ShaderWall contributors',
    '# This file is distributed under the same license as the ShaderWall package.',
    '#',
)
POT_FIELDS = (
    'Project-Id-Version: ShaderWall',
    'Report-Msgid-Bugs-To: https://github.com/s-ilent/shaderwall/issues',
)


def pot_header(date):
    fields = list(POT_FIELDS)
    if date:
        fields.append(f'POT-Creation-Date: {date}')
    fields += ('MIME-Version: 1.0', 'Content-Type: text/plain; charset=UTF-8',
               'Content-Transfer-Encoding: 8bit')
    return '\n'.join(POT_COMMENTS + ('msgid ""', 'msgstr ""')
                     + tuple(f'"{field}\\n"' for field in fields))


def split_blocks(path):
    """Return (newline, message blocks) for one PO or POT source."""
    data = path.read_bytes()
    newline = b'\r\n' if b'\r\n' in data else b'\n'
    return newline, [block for block in data.rstrip(b'\r\n').split(newline + newline) if block.strip()]


def join_blocks(newline, blocks):
    return (newline + newline).join(blocks) + newline


STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')
ESCAPES = {'n': '\n', 't': '\t', '"': '"', '\\': '\\'}


def decode_string(raw):
    """The text of one PO string field, including its continuation lines."""
    return ''.join(re.sub(r'\\(.)', lambda match: ESCAPES.get(match.group(1), match.group(1)), part)
                   for part in STRING.findall(raw))


PLACEHOLDER = re.compile(r'\{([^{}]*)\}')


def placeholders(text):
    """The argument field of each std::format placeholder, in order."""
    return [match.group(1).split(':', 1)[0] for match in PLACEHOLDER.finditer(text)]


def format_problems(english, translated):
    """Placeholder mismatches between a message and its translation.

    msgfmt --check-format compares a translation with the msgid. Once the key is
    an ID the msgid has no placeholders, so this compares with the English
    reference instead and keeps the same protection.
    """
    if not english or not translated:
        return []
    want, got = placeholders(english), placeholders(translated)
    if not want:
        return []
    if len(want) != len(got):
        return [f'has {len(got)} placeholder(s), the English has {len(want)}']
    if {field for field in want if field} != {field for field in got if field}:
        return ['names or numbers a different placeholder argument than the English']
    return []


def translations(block):
    """The non-empty msgstr values of one block, by plural index."""
    found, current = {}, None
    for line in block.decode('utf-8').splitlines():
        head = line.split(' ', 1)[0]
        if head == 'msgstr':
            current = 0
            found[current] = line[len(head) + 1:]
        elif head.startswith('msgstr[') and head.endswith(']'):
            current = int(head[len('msgstr['):-1])
            found[current] = line.split(' ', 1)[1] if ' ' in line else ''
        elif current is not None and line.startswith('"'):
            found[current] += line
        else:
            current = None
    return {index: decode_string(raw) for index, raw in found.items() if decode_string(raw)}


def message_fields(block):
    """Decoded msgctxt, msgid and msgid_plural of one block."""
    fields, current = {}, None
    for line in block.decode('utf-8').splitlines():
        head = line.split(' ', 1)[0]
        if head in ('msgctxt', 'msgid', 'msgid_plural'):
            current = head
            fields[head] = line[len(head) + 1:]
        elif current and line.startswith('"'):
            fields[current] += line
        else:
            current = None
    return {name: decode_string(value) for name, value in fields.items()}


def message_key(block):
    """(msgctxt, msgid) of one block, decoded."""
    fields = message_fields(block)
    return fields.get('msgctxt', ''), fields.get('msgid', '')


def copy_problems(block):
    """User-facing copy smells: fragments, marketing wording and emoji.

    A message is read by a person, not by the implementation. Half a sentence
    glued to a number cannot be translated, a marketing verb says nothing, and
    an emoji is decoration where words belong.
    """
    fields = message_fields(block)
    problems = []
    for name in ('msgid', 'msgid_plural'):
        text = fields.get(name)
        if text is None:
            continue
        if text != text.strip():
            problems.append(f'fragment {text!r}')
        for smell, pattern in (('marketing wording', MARKETING), ('emoji', EMOJI)):
            match = pattern.search(text)
            if match:
                problems.append(f'{smell} {match.group(0)!r}')
    return problems


def sort_key(block):
    """gettext's order: by message text, with the context as tie-break."""
    context, msgid = message_key(block)
    return msgid, context


def is_header(block):
    return any(line == 'msgid ""' for line in block.decode('utf-8').splitlines())


def active_entries(blocks):
    """(header or None, active blocks, obsolete blocks) in file order."""
    header = blocks[0] if blocks and is_header(blocks[0]) else None
    rest = blocks[1:] if header else blocks
    return (header, [block for block in rest if not block.startswith(b'#~')],
            [block for block in rest if block.startswith(b'#~')])


def unique(blocks):
    seen, kept = set(), []
    for block in blocks:
        key = message_key(block)
        if key not in seen:
            seen.add(key)
            kept.append(block)
    return kept


def strip_locations(path):
    """Drop '#: file:line' comments from a PO or POT source in place.

    Operates on bytes so the file keeps its encoding and its line endings.
    """
    data = path.read_bytes()
    kept = b''.join(line for line in data.splitlines(keepends=True) if not LOCATION.match(line))
    if kept != data:
        path.write_bytes(kept)


def normalise_po(path):
    """Strip locations, deduplicate and sort one catalogue source in place."""
    strip_locations(path)
    newline, blocks = split_blocks(path)
    header, entries, obsolete = active_entries(blocks)
    entries.sort(key=sort_key)
    kept = unique(entries)
    path.write_bytes(join_blocks(newline, ([header] if header else []) + kept + obsolete))


def normalise_pot(path):
    """Rewrite the template with canonical metadata and ordered unique messages."""
    strip_locations(path)
    newline, blocks = split_blocks(path)
    header, entries, obsolete = active_entries(blocks)
    text = header.decode('utf-8') if header else ''
    match = CREATION_DATE.search(text)
    entries.sort(key=sort_key)
    body = unique(entries) + obsolete
    head = pot_header(match.group(1) if match else '').replace('\n', newline.decode()).encode('utf-8')
    path.write_bytes(head + newline if not body else head + newline + newline + join_blocks(newline, body))


def unescape_cpp(text):
    return re.sub(r'\\(.)', lambda match: CPP_ESCAPES.get(match.group(1), match.group(1)), text)


def add_reference(references, key, english, where):
    if references.setdefault(key, english) != english:
        raise SystemExit(f'{where}: message ID {key!r} has two different English texts')


def english_references(folder):
    """Map each message ID to its English fallback, read from the sources."""
    references = {}
    for path in sorted(folder.rglob('*')):
        if path.suffix not in ('.h', '.cpp'):
            continue
        text = path.read_text(encoding='utf-8', errors='ignore')
        for match in ID_CALL.finditer(text):
            add_reference(references, match.group(1), unescape_cpp(match.group(2)), path.name)
        for match in NFORMAT_CALL.finditer(text):
            add_reference(references, match.group(1), unescape_cpp(match.group(2)), path.name)
        for match in NATIVE_ROW.finditer(text):
            add_reference(references, match.group(1), unescape_cpp(match.group(2)), path.name)
    return references


def annotate_english(pot, folder):
    """Attach the English text of every ID-keyed message as a comment.

    The ID is the catalogue key, so this comment is the only place a translator
    can read what the message says. An ID with no template entry means the call
    was not extracted, which is a failure rather than a silent omission.
    """
    references = english_references(folder)
    if not references:
        return
    newline, blocks = split_blocks(pot)
    header, entries, obsolete = active_entries(blocks)
    rewritten = []
    for block in entries:
        english = references.pop(message_key(block)[1], None)
        if english is None or b'#. English: ' in block:
            rewritten.append(block)
            continue
        comment = '#. English: ' + english.replace('\n', '\\n')
        rewritten.append(comment.encode('utf-8') + newline + block)
    if references:
        raise SystemExit('No template entry for message ID(s): ' + ', '.join(sorted(references))
                         + '; is the call inside a keyword the extractor knows?')
    pot.write_bytes(join_blocks(newline, ([header] if header else []) + rewritten + obsolete))


def header_problems(path):
    """Header fields a catalogue needs before the runtime can trust it."""
    if path.suffix != '.po':
        return []
    _, blocks = split_blocks(path)
    header = blocks[0].decode('utf-8') if blocks and is_header(blocks[0]) else ''
    fields = dict(re.findall(r'^"([A-Za-z-]+): ?(.*)\\n"$', header, re.M))
    problems = []
    language = fields.get('Language', '')
    if language != path.stem:
        problems.append(f'{path.name}: header Language is {language!r}, expected {path.stem!r}')
    if not fields.get('Plural-Forms'):
        problems.append(f'{path.name}: header has no Plural-Forms')
    if 'charset=UTF-8' not in fields.get('Content-Type', ''):
        problems.append(f'{path.name}: header Content-Type is not UTF-8')
    if not fields.get('Content-Transfer-Encoding'):
        problems.append(f'{path.name}: header has no Content-Transfer-Encoding')
    return problems


def source_problems(folder):
    """Every reason a catalogue source is not canonical, newest state only."""
    problems = []
    for path in sorted(folder.glob('*.po')) + sorted(folder.glob('*.pot')):
        problems.extend(header_problems(path))
        _, blocks = split_blocks(path)
        for number, line in enumerate(path.read_bytes().splitlines(), 1):
            if LOCATION.match(line):
                problems.append(f'{path.name}:{number}: location comment')
                break
        header, entries, _ = active_entries(blocks)
        identities = [message_key(block) for block in entries]
        order = [sort_key(block) for block in entries]
        duplicates = sorted({key for key in identities if identities.count(key) > 1})
        if duplicates:
            problems.append(f'{path.name}: duplicate message {duplicates[0][1]!r}')
        if order != sorted(order):
            problems.append(f'{path.name}: messages are not in gettext key order')
        for block in entries:
            for problem in copy_problems(block):
                problems.append(f'{path.name}: {message_key(block)[1]!r}: {problem}')
            key = message_key(block)[1]
            if ID_SHAPE.match(key) and b'#. English: ' not in block:
                problems.append(f'{path.name}: message ID {key!r} has no English reference')
            english = re.search(r'^#\. English: (.*)$', block.decode('utf-8'), re.M)
            if english:
                plural_english = message_fields(block).get('msgid_plural', english.group(1))
                for index, text in translations(block).items():
                    source = english.group(1) if index == 0 else plural_english
                    for problem in format_problems(source, text):
                        suffix = '' if index == 0 else f'[{index}]'
                        problems.append(f'{path.name}: {key!r}{suffix} {problem}')
        if path.suffix == '.pot':
            match = CREATION_DATE.search(header.decode('utf-8') if header else '')
            expected = pot_header(match.group(1) if match else '')
            actual = header.decode('utf-8').replace('\r\n', '\n') if header else ''
            if actual != expected:
                problems.append(f'{path.name}: header is not the ShaderWall template metadata')
    if problems:
        print('FAIL: catalogue sources are not canonical:', file=sys.stderr)
        for problem in problems:
            print('  ' + problem, file=sys.stderr)
        return 1
    return 0


def template_messages(path):
    """(msgctxt, msgid, msgid_plural) of every message in a template."""
    _, blocks = split_blocks(path)
    _, entries, _ = active_entries(blocks)
    messages = []
    for block in entries:
        fields = message_fields(block)
        messages.append((fields.get('msgctxt', ''), fields.get('msgid', ''), fields.get('msgid_plural', '')))
    return messages


def compare_template(committed, fresh):
    """Problems where the committed template and a fresh extraction disagree.

    Header fields such as the creation date are not messages, so a rebuild that
    changed nothing textual compares equal.
    """
    old, new = template_messages(committed), template_messages(fresh)
    if old == new:
        return []
    problems = [f'template has a stale message {msgid!r}' for _, msgid, _ in sorted(set(old) - set(new))]
    problems += [f'template is missing the message {msgid!r}' for _, msgid, _ in sorted(set(new) - set(old))]
    if not problems:
        problems.append('template messages are out of order or repeated')
    return problems


def prime(args):
    """Run the native string generator inside this repository."""
    subprocess.run([sys.executable, str(ROOT / "tools" / "native_strings.py"), *args], cwd=ROOT, check=True)


def run(args, quiet=False):
    if not quiet:
        print('+', subprocess.list2cmdline([str(a) for a in args]), flush=True)
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True)


def extract(xgettext, pot, quiet=False):
    """Run xgettext over the product sources and canonicalise the template."""
    # Native surfaces are plain Win32 and cannot call the adapter, so their
    # msgids are emitted as gettext() calls for the extractor alone. Without
    # this the tray and the screensaver would never appear in a catalogue.
    fragment = ROOT / 'build' / 'locale-extract' / 'native_strings.cpp'
    prime(['--mode', 'pot', '--out', fragment])
    paths = sorted(p.relative_to(ROOT).as_posix() for p in (ROOT / 'src').rglob('*') if p.suffix in ('.h', '.cpp'))
    paths.append(fragment.relative_to(ROOT).as_posix())
    run([xgettext, '--language=C++', '--from-code=UTF-8', '--keyword=', '--no-location',
         '--add-comments=TRANSLATORS:',
         '--package-name=ShaderWall', '--copyright-holder=ShaderWall contributors',
         '--force-po', '--output', pot] + [f'--keyword={k}' for k in KEYWORDS]
        + paths, quiet=quiet)
    annotate_english(pot, ROOT / 'src')
    normalise_pot(pot)


def shipped_languages(folder):
    """Tags declared in LINGUAS, or None when the project ships every .po."""
    manifest = folder / 'LINGUAS'
    if not manifest.is_file():
        return None
    tags = []
    for line in manifest.read_text(encoding='utf-8').splitlines():
        tags.extend(line.split('#', 1)[0].split())
    return tags


def catalogues(folder):
    shipped = shipped_languages(folder)
    for po in sorted(folder.glob('*.po')):
        if not TAG.fullmatch(po.stem) or po.stem == 'en':
            raise ValueError(f'Invalid catalogue filename: {po.name}')
        if shipped is not None and po.stem not in shipped:
            continue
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
        extract(args.xgettext, pot)
    elif args.command == 'merge':
        if not pot.is_file(): parser.error('Run extract first')
        for po in catalogues(folder):
            run([args.msgmerge, '--update', '--previous', '--backup=none', po, pot])
            normalise_po(po)
    elif args.command == 'verify':
        if source_problems(folder):
            return 1
        # A template nobody re-extracts drifts: a message added to the source
        # never reaches a translator, and a removed one keeps being translated.
        # Missing xgettext is a skip, matching the fixture check; a real
        # disagreement is a failure.
        if pot.is_file() and shutil.which(args.xgettext):
            with tempfile.TemporaryDirectory(prefix='sw-locale-drift-') as temp:
                fresh = Path(temp) / 'shaderwall.pot'
                extract(args.xgettext, fresh, quiet=True)
                drift = compare_template(pot, fresh)
            if drift:
                print('FAIL: the committed template does not match the sources:', file=sys.stderr)
                for problem in drift:
                    print('  ' + problem, file=sys.stderr)
                return 1
            print('PASS: the committed template matches a fresh extraction')
        else:
            print('SKIP: xgettext is not installed, so the template cannot be compared with the sources')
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
        # The build stages these now, so a missing compiler is a build failure
        # with a readable reason rather than a traceback from the first spawn.
        if not shutil.which(args.msgfmt):
            print(f'FAIL: {len(files)} catalogue source(s) present but msgfmt is not installed', file=sys.stderr)
            return 1
        for po in files:
            run([args.msgfmt, '--check', '--check-format', '-o', out / (po.stem + '.mo'), po])


if __name__ == '__main__':
    # The exit code is the gate: validate_locale.cmd only sees a failure if
    # main()'s return value reaches the shell.
    sys.exit(main())

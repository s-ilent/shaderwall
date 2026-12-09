#!/usr/bin/env python3
"""Inventory display text that bypasses the localisation helpers.

The extractor only sees a string inside a keyword call, so a literal handed
straight to ImGui is invisible to the catalogue. This scan finds those literals
and compares them with a committed baseline: a new one fails the gate, and one
that is gone is reported so the baseline can shrink.

A line may carry `// locale-audit: ignore` when the literal is not user-facing
text, such as an ImGui ID, a printf format or a private validation harness.

The scan is line-based and deliberately conservative: it reads the argument
list of known display calls only, so a literal on a later line of a multi-line
call is not seen. It is a floor for regressions, not a proof of coverage.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('src',)
DISPLAY = re.compile(
    r'\b(?:ImGui::(?:Text|TextUnformatted|TextDisabled|TextWrapped|TextColored|BulletText|LabelText|'
    r'SetTooltip|Button|SmallButton|Checkbox|RadioButton|MenuItem|Selectable|BeginCombo|BeginPopupModal|'
    r'BeginTabItem|CollapsingHeader|TreeNode|InputText|InputTextWithHint|InputFloat|InputInt|Combo|'
    r'SliderFloat|SliderInt|ProgressBar)|swui::(?:section|caption|label|help_tip|disclosure|text|button|'
    r'toggle|range))\s*\(')
LOCALISED = re.compile(r'\b(?:tr|trc|fl|tl|tl_id|label|labelc|format|nformat|N_)\s*\(\s*$')
LITERAL = re.compile(r'(?<!L)"((?:[^"\\]|\\.)*)"')
IGNORE = re.compile(r'//\s*locale-audit:\s*ignore\b')
IDENTITY = re.compile(r'^(?:##|#)')
# A printf/std::format placeholder sequence: the catalogue validates these, and
# a translator edits them with the format contract in front of them.
FORMAT = re.compile(r'%[-#0-9.+ ]*[A-Za-z]')


def literals(line):
    """Display literals in one source line that no helper wraps.

    Only the first argument after the call is read, because that is where the
    displayed text of these calls lives. A literal nested deeper is left to
    review, not guessed at.
    """
    if IGNORE.search(line):
        return []
    found = []
    for call in DISPLAY.finditer(line):
        match = LITERAL.match(line, call.end())
        if not match:
            continue
        text = match.group(1)
        if not text.strip() or IDENTITY.match(text) or FORMAT.search(text):
            continue
        if LOCALISED.search(line[:match.start()]):
            continue
        found.append(text)
    return found


def scan(folders=SOURCES):
    """Sorted (relative path, literal) pairs, one per distinct use."""
    entries = set()
    for folder in folders:
        for path in sorted((ROOT / folder).rglob('*')):
            if path.suffix not in ('.h', '.cpp'):
                continue
            for line in path.read_text(encoding='utf-8', errors='ignore').splitlines():
                for text in literals(line):
                    entries.add((path.relative_to(ROOT).as_posix(), text))
    return sorted(entries)


def read_baseline(path):
    entries = set()
    if not path.is_file():
        return entries
    for line in path.read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        name, _, text = line.partition('|')
        entries.add((name, text))
    return entries


def write_baseline(path, entries):
    lines = ['# Display literals that still bypass the localisation helpers.',
             '# Regenerate with: python tools/locale_audit.py --write tools/locale_literals.txt',
             '# Format: path|literal']
    lines += [f'{name}|{text}' for name, text in sorted(entries)]
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', type=Path, help='fail on literals absent from this baseline')
    parser.add_argument('--write', type=Path, help='rewrite this baseline from the tree')
    args = parser.parse_args()
    entries = scan()
    if args.write:
        write_baseline(args.write, entries)
        print(f'Wrote {len(entries)} entries to {args.write}')
        return 0
    if args.check:
        baseline = read_baseline(args.check)
        added = sorted(set(entries) - baseline)
        fixed = sorted(baseline - set(entries))
        for name, text in added:
            print(f'FAIL: unlocalised display text {text!r} in {name}', file=sys.stderr)
        for name, text in fixed:
            print(f'note: {text!r} in {name} is no longer found; regenerate the baseline')
        if added:
            print('Wrap the text in a localisation helper, or mark the line with '
                  '"// locale-audit: ignore" when it is not user-facing.', file=sys.stderr)
            return 1
        print(f'PASS: {len(entries)} display literals, none new against the baseline')
        return 0
    for name, text in entries:
        print(f'{name}: {text!r}')
    return 0


if __name__ == '__main__':
    sys.exit(main())

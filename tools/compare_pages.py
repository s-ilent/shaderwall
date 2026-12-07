"""Compare two exported page sets.

Default mode proves reproducibility: the page export pins its render epoch and
uses a fixed fixture profile, so two exports of the same build must be
pixel-identical. Any difference fails the gate.

--baseline compares a fresh export against an accepted visual baseline kept
outside the repository. Differences are reported as changed pages for a human to
review and do not fail, so stored reference images never gate a visual change.
Structural faults (empty export, mismatched page sets, an absent requested page)
fail in both modes.

    python tools/compare_pages.py <before> <after> [page.png ...]
    python tools/compare_pages.py --baseline <baseline> <export>
"""
import sys
from pathlib import Path

from PIL import Image, ImageChops


def load(path):
    # Exports carry an alpha channel whose value is constant within a run but may
    # differ between builds, which is invisible once composited. Compare RGB only.
    with Image.open(path) as image:
        return image.convert('RGB')


def page_difference(a, b):
    """Return (changed pixel count, bbox) where any RGB channel differs.

    Reducing the difference to luminance lets channel differences cancel and
    rounds small ones to zero, so the channels are compared separately.
    """
    red, green, blue = ImageChops.difference(a, b).split()
    diff = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return sum(1 for value in diff.tobytes() if value), diff.getbbox()


def compare(left, right, names=None, baseline=False):
    """Return (exit code, report lines) for two page export directories.

    Without an explicit *names* manifest both directories must hold the same
    pages. With one, the manifest must also name every exported page: a subset
    would let unlisted pages pass unexamined.
    """
    left, right = Path(left), Path(right)
    mode = 'baseline' if baseline else 'reproducibility'
    lines = []

    def listing(directory):
        if not directory.is_dir():
            lines.append(f'{directory}: not a directory')
            return None
        return sorted(page.name for page in directory.glob('*.png'))

    before, after = listing(left), listing(right)
    for directory, pages in ((left, before), (right, after)):
        if pages == []:
            lines.append(f'{directory}: no PNG pages found')
    if before is None or after is None:
        lines.append(f'{mode}: cannot compare a missing directory')
        return 1, lines
    if not before or not after:
        lines.append(f'{mode}: page export is empty')
        return 1, lines

    structural = []
    if names is None:
        requested = before
    else:
        requested = list(dict.fromkeys(names))
        present = set(before) | set(after)
        for name in requested:
            if name not in before:
                structural.append(f'{name}: requested page missing from before')
            if name not in after:
                structural.append(f'{name}: requested page missing from after')
        for name in sorted(present - set(requested)):
            structural.append(f'{name}: present in the export but not in the requested manifest')
    for name in sorted(set(before) - set(after)):
        structural.append(f'{name}: only in before')
    for name in sorted(set(after) - set(before)):
        structural.append(f'{name}: only in after')
    if structural:
        lines.extend(structural)
        lines.append(f'{mode}: page manifest mismatch')
        return 1, lines

    changed = 0
    unreadable = 0
    for name in requested:
        try:
            a, b = load(left / name), load(right / name)
        except OSError as exc:
            lines.append(f'{name}: unreadable ({exc})')
            unreadable += 1
            continue
        if a.size != b.size:
            lines.append(f'{name}: changed (size {a.size} -> {b.size})' if baseline
                         else f'{name}: size differs {a.size} vs {b.size}')
            changed += 1
            continue
        pixels, box = page_difference(a, b)
        if not pixels:
            lines.append(f'{name}: identical')
            continue
        changed += 1
        total = a.size[0] * a.size[1]
        if baseline:
            lines.append(f'{name}: changed ({pixels} px of {total}, bbox {box})')
        else:
            lines.append(f'{name}: {pixels} px of {total} differ, bbox {box}')

    total = len(requested)
    if baseline:
        lines.append(f'baseline: {total} pages compared, {changed} changed, {unreadable} unreadable')
        return (1 if unreadable else 0), lines
    if changed or unreadable:
        lines.append(f'reproducibility: {changed} of {total} pages differ, {unreadable} unreadable')
        return 1, lines
    lines.append(f'reproducibility: {total} pages identical')
    return 0, lines


def main(argv):
    baseline = '--baseline' in argv
    positional = [arg for arg in argv if arg != '--baseline']
    if len(positional) < 2:
        print('usage: compare_pages.py [--baseline] <before> <after> [page.png ...]', file=sys.stderr)
        return 2
    left, right, *names = positional
    code, lines = compare(left, right, names or None, baseline)
    print('\n'.join(lines))
    return code


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

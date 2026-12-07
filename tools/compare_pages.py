"""Compare two exported page sets and report where they differ.

The page export pins its render epoch and uses a fixed fixture profile, so two
exports of the same build must be pixel-identical. A difference means either the
build changed or something is still reading the clock or the environment, which
this reports per page with a bounding box so the cause is visible.

Exits non-zero when any page differs, so it can be used as a regression gate:

    python tools/compare_pages.py <before> <after>
"""
import sys
from pathlib import Path

from PIL import Image, ImageChops

left = Path(sys.argv[1])
right = Path(sys.argv[2])
names = sys.argv[3:] or sorted(p.name for p in left.glob('*.png'))


def load(path):
    # Exports carry an alpha channel whose value is constant within a run but may
    # differ between builds, which is invisible once composited. Compare RGB only.
    return Image.open(path).convert('RGB')


missing = 0
differing = 0
for name in names:
    try:
        a = load(left / name)
        b = load(right / name)
    except OSError as exc:
        print(f'{name}: unreadable ({exc})')
        missing += 1
        continue
    if a.size != b.size:
        print(f'{name}: size differs {a.size} vs {b.size}')
        differing += 1
        continue
    diff = ImageChops.difference(a, b)
    box = diff.getbbox()
    if box is None:
        print(f'{name}: identical')
        continue
    total = a.size[0] * a.size[1]
    # Histogram bin 0 is the pixels where every channel matches.
    histogram = diff.convert('L').histogram()
    changed = total - histogram[0]
    print(f'{name}: {changed} px of {total} differ, bbox {box}')
    differing += 1

if names and not differing and not missing:
    print(f'{len(names)} pages identical')
sys.exit(1 if differing or missing else 0)

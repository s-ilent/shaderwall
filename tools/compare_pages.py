"""Compare two exported page sets and report where they differ.

The export path renders live counters, so a whole-file hash is not a stable
comparison. This reports per-page differing pixels and their bounding box.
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


for name in names:
    try:
        a = load(left / name)
        b = load(right / name)
    except OSError as exc:
        print(f'{name}: unreadable ({exc})')
        continue
    if a.size != b.size:
        print(f'{name}: size differs {a.size} vs {b.size}')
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

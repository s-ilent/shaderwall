#!/usr/bin/env python3
"""Compare the original Aurora HTML against the native HLSL port.

The original page is a WebGL fragment shader with a browser shell around it. What
can be checked exactly, without a browser and without floating-point rendering
differences, is the data the artwork is authored from: the eight spectral
palettes, the four optics presets, the selector option names, and the declared
slider defaults and ranges. A translation error in any of those is observable
here; a runtime difference is the job of the rendered sweeps.

Usage:
    python tools/aurora_parity.py <aurora_v4.html> <shaders/aurora-space.hlsl>
"""
import argparse
import pathlib
import re
import sys

# The eight authored palettes, in declaration order. Each is
# (side, mid, bright, cool) as three floats.
PALETTE_ORDER = ['Leopard', 'Borealis', 'Snow', 'Cosmos', 'Solar', 'Nebula', 'Mono', 'Prism']


def html_palette_block(text):
    """The getPaletteColors body, which is the authored colour source."""
    start = text.find('void getPaletteColors(')
    if start < 0:
        raise SystemExit('original palette function not found')
    # The function ends at the first line that closes it at column 0.
    end = text.find('\n      }', start)
    if end < 0:
        end = text.find('\n}', start)
    return text[start:end]


def vec3_values(block, name):
    """Every vec3 triple assigned to `name` inside the block, in order."""
    out = []
    for m in re.finditer(re.escape(name) + r'\s*=\s*vec3\(\s*([^)]*)\)', block):
        parts = [p.strip() for p in m.group(1).split(',')]
        if len(parts) == 3:
            out.append(tuple(float(p) for p in parts))
    return out


def hlsl_palette_block(text):
    start = text.find('void getPaletteColors(')
    if start < 0:
        raise SystemExit('native palette function not found')
    end = text.find('\n}', start)
    return text[start:end]


def hlsl_vec3_values(block, name):
    out = []
    for m in re.finditer(r'\b' + re.escape(name) + r'\s*=\s*float3\(\s*([^)]*)\)', block):
        parts = [p.strip() for p in m.group(1).split(',')]
        if len(parts) == 3:
            out.append(tuple(float(p) for p in parts))
    return out


def close(a, b, tolerance=1e-6):
    return all(abs(x - y) <= tolerance for x, y in zip(a, b))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('html', type=pathlib.Path)
    parser.add_argument('hlsl', type=pathlib.Path)
    args = parser.parse_args()

    html = args.html.read_text(encoding='utf-8', errors='replace')
    hlsl = args.hlsl.read_text(encoding='utf-8', errors='replace')
    checks = []

    def check(ok, what):
        checks.append((ok, what))

    # 1. Every static palette constant is reproduced exactly. Prism (index 7)
    #    computes mid/bright/cool from cos(), so only its side colour is a
    #    literal; the other seven palettes declare all four.
    src_block = html_palette_block(html)
    dst_block = hlsl_palette_block(hlsl)
    expected = {'cSide': 8, 'cMid': 7, 'cBright': 7, 'cCool': 7}
    for channel, want in expected.items():
        src = vec3_values(src_block, channel)
        dst = hlsl_vec3_values(dst_block, channel)
        check(len(src) == want, f'{channel}: original has {len(src)} static entries, expected {want}')
        check(len(dst) == want, f'{channel}: native has {len(dst)} static entries, expected {want}')
        for i, (a, b) in enumerate(zip(src, dst)):
            label = PALETTE_ORDER[i] if i < len(PALETTE_ORDER) else str(i)
            check(close(a, b), f'{channel}[{label}] {a} != {b}')
    # Prism stays computed rather than baked to a constant.
    check('shift' in dst_block and 'cos' in dst_block, 'Prism palette is no longer computed')

    # 2. The custom palette reads the four authored colours, not literals.
    check('swParam_side' in dst_block and 'swParam_cool' in dst_block,
          'custom palette does not read the authored colours')

    # 3. Selector option names match the original page's buttons.
    for attr, kind in (('palette', 'palette'), ('variant', 'model')):
        names = re.findall(r'data-' + attr + r'="(\d+)">(?:<span>\d+</span>)?([^<]+)</button>', html)
        labels = [name.strip() for _, name in names]
        check(bool(labels), f'original {kind} buttons not found')
        for label in labels:
            check(label in hlsl, f'{kind} option "{label}" missing from the native declaration')

    # 4. Every optics preset the page exposes is declared natively.
    for label in ('OS X 10.5', 'Vivid', 'Midnight', 'Dream'):
        check(f'"{label}"' in hlsl, f'preset "{label}" missing from the native declaration')

    # 5. The slider defaults and ranges survive the port. `drift` is declared
    #    even though the host, not the shader, now reads it to advance the phase.
    for key in ('exposure', 'glow', 'star_boost', 'spread', 'drift'):
        check(re.search(r'@shaderwall param \w+ ' + key + r' ', hlsl) is not None,
              f'parameter "{key}" missing from the native declaration')

    # 6. The original applies a tone-map fit and a dither that the host now owns.
    #    Matching the word alone would hit the calibration comments, so look for
    #    an actual transfer function being applied to the output.
    for banned in (r'\bACES\w*\s*\(', r'\bign\s*\(', r'\bsrgbEncode\s*\(', r'\bdither\s*\('):
        check(re.search(banned, hlsl) is None, f'native kernel still applies the original display step {banned}')
    check('aces' in html.lower(), 'original page no longer applies an ACES fit')

    failed = [what for ok, what in checks if not ok]
    for ok, what in checks:
        if not ok:
            print('FAIL', what, file=sys.stderr)
    if failed:
        print(f'{len(failed)} of {len(checks)} Aurora parity checks failed', file=sys.stderr)
        return 1
    print(f'{len(checks)} Aurora authoring parity checks passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())

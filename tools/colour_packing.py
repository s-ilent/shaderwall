#!/usr/bin/env python3
"""Reference colour packing for the optical validation harness.

The production runtime converts colour parameters from authored sRGB to linear
light in swparam::pack. The reference harness must do the same or its renders
disagree with the shipping shader by a gamma step. This module is the single
implementation both reference scripts import.

Not a validator itself; tools/shader_metadata.py remains the wire authority for
declaration parsing.
"""
import struct

try:  # the bundle ships its own copy beside the scripts
    import shader_metadata as m
except ImportError:  # pragma: no cover - the repo copy is used during review
    m = None


def srgb_to_linear(x):
    """Match swparam::srgb_to_linear exactly, including the toe breakpoint."""
    return x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4


def linear_to_srgb(x):
    return 12.92 * x if x <= 0.0031308 else 1.055 * (x ** (1 / 2.4)) - 0.055


def pack_colour(values):
    """Three sRGB components to linear float bits, as the runtime does."""
    if len(values) != 3:
        raise ValueError("Colour requires three components")
    return struct.pack('<fff', *(srgb_to_linear(float(v)) for v in values))


def pack(schema, values):
    """Pack a schema into the std140 uvec4 slots the production ABI expects.

    Float/int/enum/bool occupy word 0. Colour occupies words 0..2 as linear
    floats, matching swparam::pack, so a colour parameter behaves identically in
    the reference harness and in the shipping shader.
    """
    data = b''
    for p in schema.params:
        v = values.get(p.key, p.default)
        if p.kind == 'float':
            data += struct.pack('<fIII', v, 0, 0, 0)
        elif p.kind in ('int', 'enum', 'bool'):
            data += struct.pack('<iIII', v, 0, 0, 0)
        elif p.kind == 'color':
            linear = [srgb_to_linear(float(x)) for x in v]
            data += struct.pack('<fffI', *linear, 0)
        else:
            raise ValueError(p.kind)
    return data

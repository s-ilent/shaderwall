"""Offline metadata front end. No external dependencies; native parser is the wire authority.
Not wired into production packer until the graph input ABI is enabled.
"""
from dataclasses import dataclass, field
import math
import re
import struct

LIMIT = 4096
PREFIX = '// @shaderwall '
KEY = re.compile(r'[A-Za-z][A-Za-z0-9_]{0,47}\Z')
DECIMAL = re.compile(r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?\Z')
INTEGER = re.compile(r'[+-]?[0-9]+\Z')


def tokens(rest):
    result = []
    i = 0
    while i < len(rest):
        if rest[i] in ' \t\r':
            i += 1
            continue
        if rest[i] == '"':
            i += 1
            s = ''
            while i < len(rest) and rest[i] != '"':
                if rest[i] == '\\':
                    i += 1
                    if i == len(rest) or rest[i] not in '\\"':
                        raise ValueError('Invalid label escape')
                s += rest[i]
                i += 1
            if i == len(rest) or (i + 1 < len(rest) and rest[i+1] not in ' \t\r'):
                raise ValueError('Invalid quoted token')
            i += 1
            if not 1 <= len(s.encode('utf-8')) <= 96 or any(ord(c) < 32 or 127 <= ord(c) <= 159 for c in s):
                raise ValueError('Invalid label')
            result.append((s, True))
        else:
            start = i
            while i < len(rest) and rest[i] not in ' \t\r':
                if rest[i] in '\\"':
                    raise ValueError('Invalid unquoted token')
                i += 1
            result.append((rest[start:i], False))
    return result


def word(t):
    if t[1]:
        raise ValueError('Expected unquoted token')
    return t[0]


def label(t):
    if not t[1]:
        raise ValueError('Expected quoted label')
    return t[0]


def number(t, integer=False):
    s = word(t)
    if not (INTEGER if integer else DECIMAL).fullmatch(s):
        raise ValueError('Invalid decimal number')
    if integer:
        v = int(s)
        if not -(1 << 31) <= v < (1 << 31):
            raise ValueError('Invalid int32')
    else:
        try:
            v = struct.unpack('<f', struct.pack('<f', float(s)))[0]
        except (OverflowError, struct.error) as e:
            raise ValueError('Invalid float32') from e
        if not math.isfinite(v):
            raise ValueError('Invalid float32')
    return v


def boolean(t):
    s = word(t)
    if s not in ('true', 'false'):
        raise ValueError('Invalid boolean')
    return s == 'true'


@dataclass
class Param:
    kind: str
    key: str
    label: str
    default: object
    lo: object = None
    hi: object = None
    options: tuple = ()

    def value(self, t):
        if self.kind == 'color':
            if len(t) != 3:
                raise ValueError('Colour requires three components')
            v = tuple(number(x) for x in t)
            if not all(0 <= x <= 1 for x in v):
                raise ValueError('Colour outside range')
            return v
        if len(t) != 1:
            raise ValueError('Expected scalar value')
        if self.kind == 'bool':
            return boolean(t[0])
        v = number(t[0], self.kind in ('int', 'enum'))
        if not self.lo <= v <= self.hi:
            raise ValueError('Value outside range')
        return v


@dataclass
class Schema:
    params: list = field(default_factory=list)
    presets: dict = field(default_factory=dict)
    cursor: bool = False
    wire: str = ''
    size: int = 0

    def declaration(self, name, rest):
        line = PREFIX + name + rest + '\n'
        # Native accounting plus actual wire bytes, both bounded.
        size = self.size + len((name + rest).encode('utf-8')) + 14
        if size > LIMIT or len((self.wire + line).encode('utf-8')) > LIMIT or '\r' in rest or '\x00' in rest:
            raise ValueError('Metadata exceeds wire limits')
        t = tokens(rest)
        if name == 'cursor':
            if self.cursor or t:
                raise ValueError('Duplicate or malformed cursor')
            self.cursor = True
        elif name == 'param':
            if len(self.params) >= 16 or self.presets or len(t) < 4:
                raise ValueError('Invalid parameter count/order')
            k, key = word(t[0]), word(t[1])
            if not KEY.fullmatch(key) or any(p.key == key for p in self.params):
                raise ValueError('Invalid or duplicate parameter key')
            if k in ('float', 'int') and len(t) == 6:
                lo, hi = (number(x, k == 'int') for x in t[3:5])
                p = Param(k, key, label(t[5]), None, lo, hi)
                p.default = p.value(t[2:3])
            elif k == 'bool' and len(t) == 4:
                p = Param(k, key, label(t[3]), boolean(t[2]))
            elif k == 'enum' and 5 <= len(t) <= 20:
                options = tuple(label(x) for x in t[4:])
                if len(set(options)) != len(options):
                    raise ValueError('Duplicate enum label')
                p = Param(k, key, label(t[3]), None, 0, len(options)-1, options)
                p.default = p.value(t[2:3])
            elif k == 'color' and len(t) == 6:
                p = Param(k, key, label(t[5]), None)
                p.default = p.value(t[2:5])
            else:
                raise ValueError('Invalid parameter type or count')
            self.params.append(p)
        elif name == 'preset':
            if not self.params or len(self.presets) >= 16 or not t:
                raise ValueError('Invalid preset')
            title = label(t[0])
            if title in self.presets:
                raise ValueError('Duplicate preset')
            fields = {p.key: p for p in self.params}
            values, seen = {}, set()
            i = 1
            while i < len(t):
                key = word(t[i]); i += 1
                if key in seen or key not in fields:
                    raise ValueError('Unknown or duplicate preset key')
                seen.add(key)
                p = fields[key]
                n = 3 if p.kind == 'color' else 1
                v = p.value(t[i:i+n]); i += n
                # Keep every written value, including one equal to the declared
                # default. Dropping it here would make the declaration mean
                # "unspecified" to a sparse applier and would silently re-author
                # the preset if the default later moves.
                values[key] = v
            self.presets[title] = values
        else:
            raise ValueError('Unknown metadata declaration')
        self.wire += line
        self.size = size


def parse_wire(wire):
    if not wire or len(wire.encode('utf-8')) > LIMIT or not wire.endswith('\n'):
        raise ValueError('Invalid metadata block')
    s = Schema()
    for line in wire[:-1].split('\n'):
        if not line.startswith(PREFIX):
            raise ValueError('Invalid metadata line')
        name, sep, rest = line[len(PREFIX):].partition(' ')
        s.declaration(name, sep + rest)
    if not s.params and not s.cursor:
        raise ValueError('Empty metadata schema')
    return s


def split_source(source):
    """Extract only metadata directives, leaving all legacy directives in source.
    Keep line count after continuation normalization; reject misplaced declarations.
    The existing compiler still validates remaining directives and source policy.
    """
    source = re.sub(r'\\\r?\n', '', source.removeprefix('\ufeff')).replace('\r\n', '\n')
    schema = Schema()
    code = False
    line_content = False
    i = 0
    out = []
    while i < len(source):
        if source[i] == '\n':
            line_content = False
            out.append('\n'); i += 1
        elif source[i] in ' \t\r\v\f':
            out.append(source[i]); i += 1
        elif source.startswith('/*', i):
            end = source.find('*/', i+2)
            if end == -1:
                raise ValueError('Unterminated comment')
            out.append(source[i:end+2]); i = end+2; line_content = True
        elif source.startswith('//', i):
            end = source.find('\n', i)
            if end == -1:
                end = len(source)
            comment = source[i:end]
            m = re.fullmatch(r'//[ \t]*@shaderwall[ \t]+(param|preset|cursor)(?=[ \t\r]|$)(.*)', comment)
            if m:
                if code or line_content:
                    raise ValueError('Shader metadata must precede code on its own line')
                # Canonicalize separator, not tokens or quoted text.
                rest = m[2].strip(' \t\r')
                schema.declaration(m[1], ' ' + rest if rest else '')
                out.append(' ' * len(comment))
            else:
                out.append(comment)
            i = end
        else:
            code = line_content = True
            out.append(source[i]); i += 1
    return schema, ''.join(out)


def glsl_header(schema):
    """Packed uvec4 slots intentionally mirror the existing 16-byte CPU slots.
    Distinct temporary descriptor numbers avoid Vulkan channel and LUT collisions.
    """
    lines = []
    if schema.params:
        lines.append('layout(std140, set=0, binding=10) uniform SWParameters {')
        lines.extend(f'    uvec4 swSlot{i};' for i in range(len(schema.params)))
        lines.append('} sw_parameters;')
        for i, p in enumerate(schema.params):
            slot = f'sw_parameters.swSlot{i}'
            expr = {'float': f'uintBitsToFloat({slot}.x)', 'int': f'int({slot}.x)',
                    'enum': f'int({slot}.x)', 'bool': f'{slot}.x', 'color': f'uintBitsToFloat({slot}.xyz)'}[p.kind]
            lines.append(f'#define swParam_{p.key} ({expr})')
    if schema.cursor:
        lines.extend(['layout(std140, set=0, binding=11) uniform SWCursor { uvec4 swCursorSlot; } sw_cursor;',
                      '#define iCursor (uintBitsToFloat(sw_cursor.swCursorSlot.xy))',
                      '#define iCursorValid (sw_cursor.swCursorSlot.z)',
                      '#define iCursorButtons (sw_cursor.swCursorSlot.w)'])
    return '\n'.join(lines) + ('\n' if lines else '')


def remap_hlsl(text, schema):
    """Remap only generated cbuffer declarations, never texture/sampler registers.
    Fail closed on unexpected SPIRV-Cross output; reflection is still required.
    Inactive UBOs may have been eliminated, so absence is allowed.
    """
    for name, old, new, declared in (('SWParameters', 10, 3, bool(schema.params)), ('SWCursor', 11, 4, schema.cursor)):
        pattern = re.compile(r'\bcbuffer\s+' + name + r'\s*:\s*register\s*\(\s*b' + str(old) + r'\s*\)')
        matches = list(pattern.finditer(text))
        if len(matches) > 1 or (matches and not declared):
            raise ValueError('Unexpected shader input cbuffer')
        if matches:
            text = pattern.sub(f'cbuffer {name} : register(b{new})', text, count=1)
    if re.search(r'\bregister\s*\(\s*b(?:10|11)\s*\)', text):
        raise ValueError('Unmapped shader input cbuffer')
    return text


def add_metadata(swp7, schema):
    """Insert wire block in an already validated SWP7 encoder result.
    Production must not publish SWP8 until runtime support is enabled.
    """
    if len(swp7) < 16 or swp7[:4] != b'SWP7':
        raise ValueError('Expected SWP7 encoder result')
    if not schema.wire:
        return swp7
    wire = schema.wire.encode('utf-8')
    parse_wire(schema.wire)
    if len(swp7) + 4 + len(wire) > 256 * 1024 * 1024:
        raise ValueError('Package exceeds size limit')
    return b'SWP8' + swp7[4:16] + struct.pack('<I', len(wire)) + wire + swp7[16:]

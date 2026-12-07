#!/usr/bin/env python3
"""Emit a checked diff. Works before or after single-pass replay integration."""
import difflib
from pathlib import Path
import sys


def replace(s, old, new, count=1):
    if s.count(old) != count:
        raise ValueError(f'Expected {count} occurrence(s), got {s.count(old)}: {old[:100]!r}')
    return s.replace(old, new)


def renderer(s, graph=False):
    header = '#include "d3d12_graph_texture.h"' if graph else '#include "d3d12_native_layout.h"'
    s = replace(s, header, header+'\n#include "d3d12_dirty_upload_win.h"')
    kind = 'Graph' if graph else 'Native'
    s = replace(s, '    unsigned char* mapped = nullptr;', f'''    unsigned char* mapped = nullptr;
    {kind}Uploads constantUploads{{upload_option(L"SHADERWALL_D3D12_DIRTY_UPLOADS"),
        upload_option(L"SHADERWALL_D3D12_UPLOAD_STATS")}};''')
    s = replace(s, f'        std::memset(mapped, 0, {kind}Layout::bytes);', f'''        std::memset(mapped, 0, {kind}Layout::bytes);
        constantUploads.bind(mapped);''')
    s = replace(s, '        if (mapped) upload->Unmap(0, nullptr);', f'''        report_uploads("{kind.lower()}", constantUploads.traffic, constantUploads.dirty_enabled());
        if (mapped) upload->Unmap(0, nullptr);''')
    # Match the call rather than its surrounding indentation: replay moves
    # the native call into update_native_constants(). Graph has six calls.
    s = replace(s, f'{kind}Layout::write(mapped,', 'constantUploads.write(mapped,', 6 if graph else 1)
    return s


def build(s):
    for anchor, name, source, flags in [
        ('d3d12_native_layout_test', 'd3d12_dirty_upload_test', 'd3d12_dirty_upload_test.cpp', ''),
        ('d3d12_frame_leases_test', 'd3d12_dirty_native_test', 'd3d12_dirty_native_test.cpp', '            .extra_libs = &.{"d3d12"},\n'),
        ('dxc_runtime_test', 'd3d12_dirty_dxc_test', 'd3d12_dirty_native_test.cpp', '            .flags = &.{"-DSW_DXC_EXPERIMENT"},\n            .extra_libs = &.{"d3d12"},\n')]:
        a = f'        testProgram(b, target, optimize, .{{\n            .name = "{anchor}",'
        s = replace(s, a, f'''        testProgram(b, target, optimize, .{{
            .name = "{name}",
            .out_name = "{name}.exe",
            .sources = &.{{"tests/{source}"}},
{flags}        }});
'''+a)
    return s


def generate(root):
    changes = []
    for name, edit in [('src/d3d12_single.h', renderer), ('src/d3d12_graph.h', lambda s: renderer(s, True)), ('build.zig', build)]:
        original = (root/name).read_text(encoding='utf-8')
        changed = edit(original)
        changes.extend(difflib.unified_diff(original.splitlines(keepends=True), changed.splitlines(keepends=True), 'a/'+name, 'b/'+name))
    return ''.join(changes)


if __name__ == '__main__':
    try:
        result = generate(Path(sys.argv[1]) if len(sys.argv)>1 else Path.cwd())
        sys.stdout.write(result)
    except (OSError, ValueError) as e:
        print('Dirty upload integration: '+str(e), file=sys.stderr)
        sys.exit(1)

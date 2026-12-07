#!/usr/bin/env python3
"""Fail-closed integration; emit a diff, never edit source in place."""
import difflib
from pathlib import Path
import sys


def one(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'Expected one anchor, found {s.count(old)}: {old!r}')
    return s.replace(old,new)


def device(s):
    return one(s, '    uint64_t next = 1;', '''    uint64_t next = 1;
    // Capture the requested mode once per device, including lazy graph/LUT roots.
    const bool wallpaperRoot11Requested = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_ROOT11", value, 2) == 1 && value[0] == L'1';
    }();''')


def root(s, graph=False):
    inc = '#include "d3d12_graph_texture.h"' if graph else '#include "d3d12_native_layout.h"'
    s = one(s,inc,inc+'\n#include "d3d12_root11.h"')
    old = '    return make_root(gpu, d);' if graph else '    return make_root(gpu, desc);'
    var = 'd' if graph else 'desc'
    kind = 'Graph' if graph else 'Single'
    return one(s,old,f'''    ComPtr<ID3D12RootSignature> upgraded;
    if (try_wallpaper_root11(gpu, {var}, WallpaperRoot::{kind}, upgraded)) return upgraded;
'''+old)


def build(s):
    for anchor,name,source,extra in [
        ('d3d12_native_layout_test','d3d12_root11_policy_test','d3d12_root11_policy_test.cpp',''),
        ('d3d12_frame_leases_test','d3d12_root11_test','d3d12_root11_test.cpp','            .extra_libs = &.{"d3d12"},\n'),
        ('dxc_runtime_test','d3d12_root11_dxc_test','d3d12_root11_test.cpp','            .flags = &.{"-DSW_DXC_EXPERIMENT"},\n            .extra_libs = &.{"d3d12"},\n')]:
        key=f'        testProgram(b, target, optimize, .{{\n            .name = "{anchor}",'
        s=one(s,key,f'''        testProgram(b, target, optimize, .{{
            .name = "{name}",
            .out_name = "{name}.exe",
            .sources = &.{{"tests/{source}"}},
{extra}        }});
'''+key)
    return s


def generate(base):
    chunks=[]
    for path,edit in [('src/d3d12_device.h',device),('src/d3d12_single.h',root),('src/d3d12_graph.h',lambda s: root(s,True)),('build.zig',build)]:
        before=(base/path).read_text(encoding='utf-8')
        after=edit(before)
        chunks.extend(difflib.unified_diff(before.splitlines(keepends=True),after.splitlines(keepends=True),'a/'+path,'b/'+path))
    return ''.join(chunks)


if __name__=='__main__':
    try: sys.stdout.write(generate(Path(sys.argv[1]) if len(sys.argv)>1 else Path.cwd()))
    except (OSError,ValueError) as e:
        print('Root 1.1 integration: '+str(e),file=sys.stderr)
        sys.exit(1)

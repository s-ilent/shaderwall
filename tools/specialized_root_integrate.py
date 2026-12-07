#!/usr/bin/env python3
"""Integrate after Root Signature 1.1. Fail closed if an anchor differs."""
import difflib
from pathlib import Path
import sys


def one(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'Expected one anchor, found {s.count(old)}: {old!r}')
    return s.replace(old, new)


def dxbc(s):
    s = one(s, '    bool parameters = false, cursor = false, exposure = false;\n};',
            '    bool parameters = false, cursor = false, exposure = false;\n    bool frame = false; // Reflected b0, not a guess from source text.\n};')
    return one(s, '            result.date |= bind.BindPoint == 1;',
               '            result.frame |= bind.BindPoint == 0;\n            result.date |= bind.BindPoint == 1;')


def dxil(s):
    s = one(s, '    UINT64 requiredFlags = 0;','    UINT64 requiredFlags = 0;\n    bool frame = false; // Reflected b0, including graph callers.')
    return one(s, '            b.date |= slot == 1;', '            result.frame |= slot == 0;\n            b.date |= slot == 1;')


def root11(s):
    # 1.1 conversion used to require precisely 5 CBVs for single pass. Infer
    # the compact prefix from the source signature; graph remains unchanged.
    old = '''        const UINT cbvs = kind == WallpaperRoot::Single ? 5u : 6u;
        if (!src.pParameters || (kind == WallpaperRoot::Single ? (src.NumParameters != 5 && src.NumParameters != 6) : src.NumParameters != 8))
            throw std::logic_error("Unexpected wallpaper root parameter count");'''
    new = '''        if (src.NumParameters && !src.pParameters) throw std::logic_error("Missing wallpaper root parameters");
        UINT cbvs = 6;
        if (kind == WallpaperRoot::Single) {
            if (src.NumParameters > 6 || (src.NumStaticSamplers != 0 && src.NumStaticSamplers != 2))
                throw std::logic_error("Unexpected single root parameter count");
            const UINT tables = src.NumStaticSamplers ? 1u : 0u;
            if (src.NumParameters < tables || src.NumParameters - tables > 5)
                throw std::logic_error("Unexpected single root table count");
            cbvs = src.NumParameters - tables;
        } else if (src.NumParameters != 8) {
            throw std::logic_error("Unexpected graph root parameter count");
        }'''
    return one(s,old,new)


def single(s):
    s = one(s, '#include "d3d12_native_layout.h"', '#include "d3d12_native_layout.h"\n#include "d3d12_specialized_root_policy.h"')
    s = one(s, 'inline ComPtr<ID3D12RootSignature> single_root(Device& gpu, bool useLut) {',
            '''inline ComPtr<ID3D12RootSignature> single_root(Device& gpu, bool useLut, unsigned mask = NativeRootLayout::fullMask) {
    static_assert(NativeLayout::Count == NativeRootLayout::registers.size());
    static_assert(NativeLayout::registers[0] == NativeRootLayout::registers[0] &&
                  NativeLayout::registers[1] == NativeRootLayout::registers[1] &&
                  NativeLayout::registers[2] == NativeRootLayout::registers[2] &&
                  NativeLayout::registers[3] == NativeRootLayout::registers[3] &&
                  NativeLayout::registers[4] == NativeRootLayout::registers[4]);
    const NativeRootLayout layout(mask, useLut);''')
    s = one(s, '    for (UINT i = 0; i < NativeLayout::Count; ++i) {\n        p[i].ParameterType', '    for (UINT i = 0; i < layout.count; ++i) {\n        p[i].ParameterType')
    s = one(s, '        p[i].Descriptor.ShaderRegister = NativeLayout::registers[i];', '        p[i].Descriptor.ShaderRegister = NativeLayout::registers[layout.blocks[i]];')
    for field in ('ParameterType','DescriptorTable','ShaderVisibility'):
        s = one(s, f'    p[NativeLayout::Count].{field}', f'    p[layout.count].{field}')
    s = one(s, '    desc.NumParameters = NativeLayout::Count + (useLut ? 1u : 0u);', '    desc.NumParameters = layout.parameters();')
    s = one(s, '    desc.pParameters = p;', '    desc.pParameters = desc.NumParameters ? p : nullptr;')
    s = one(s, '    ComPtr<ID3D12RootSignature> root, lutRoot;', '''    ComPtr<ID3D12RootSignature> root, lutRoot;
    // Bounded cache; the mode is captured once for this adapter generation.
    const bool specializeNativeRoot = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_SPECIALIZED_ROOT", value, 2) == 1 && value[0] == L'1';
    }();
    std::array<ComPtr<ID3D12RootSignature>, 64> specializedRoots;''')
    s = one(s, '    shader_source::Bindings bindings;\n', '''    shader_source::Bindings bindings;
    NativeRootLayout nativeLayout{};
    ID3D12RootSignature* nativeRoot = nullptr; // Owned by shared adapter cache.
''')
    old = '''    ID3D12RootSignature* graphics_root(bool useLut) {
        if (!useLut) return shared->root.Get();
        if (!shared->lutRoot) shared->lutRoot = single_root(gpu, true);
        return shared->lutRoot.Get();
    }
    std::shared_ptr<Pipeline> acquire_pipeline(const std::string& code, DXGI_FORMAT format, bool useLut) {
        auto* signature = graphics_root(useLut);
        // The vertex shader and root layouts are fixed for this device. Exact
        // pixel bytecode and RTV format identify the remaining PSO state.
        std::string key(reinterpret_cast<const char*>(&format), sizeof(format));
        key.push_back(useLut ? 1 : 0);
        key += code;
        return shared->pipelines.get(std::move(key), [&] { return single_pipeline(gpu, signature, vertex, code, format); });
    }'''
    new = '''    ID3D12RootSignature* graphics_root(const NativeRootLayout& layout) {
        if (layout.mask == NativeRootLayout::fullMask) {
            if (!layout.lut) return shared->root.Get();
            if (!shared->lutRoot) shared->lutRoot = single_root(gpu, true);
            return shared->lutRoot.Get();
        }
        auto& root = shared->specializedRoots[layout.key()];
        if (!root) root = single_root(gpu, layout.lut, layout.mask);
        return root.Get();
    }
    std::shared_ptr<Pipeline> acquire_pipeline(const std::string& code, DXGI_FORMAT format, const NativeRootLayout& layout, ID3D12RootSignature* signature) {
        // Root mode is fixed for the adapter; the compact mask and LUT bit
        // identify the exact signature used to create this PSO.
        if (!signature) throw std::logic_error("Missing native root signature");
        std::string key(reinterpret_cast<const char*>(&format), sizeof(format));
        key.push_back(static_cast<char>(layout.key()));
        key += code;
        return shared->pipelines.get(std::move(key), [&] { return single_pipeline(gpu, signature, vertex, code, format); });
    }'''
    s = one(s,old,new)
    s = one(s, 'nextPipeline = acquire_pipeline(pixel, target_format(*candidate), bindings.lut);', 'nextPipeline = acquire_pipeline(pixel, target_format(*candidate), nativeLayout, nativeRoot);')
    s = one(s, '            bindings = staged->bindings;', '            bindings = staged->bindings;\n            nativeLayout = staged->nativeLayout;\n            nativeRoot = staged->nativeRoot;')
    s = one(s, '            nextBindings = {b.date, b.display, b.lut, b.lutSlot, b.parameters, b.cursor, b.exposure};',
            '            nextBindings = {b.date, b.display, b.lut, b.lutSlot, b.parameters, b.cursor, b.exposure, inspected.frame};')
    s = one(s, '        auto nextPipeline = acquire_pipeline(code, target_format(), nextBindings.lut);', '''        const auto nextLayout = native_root_layout(shared->specializeNativeRoot, nextBindings.frame, nextBindings.date,
            nextBindings.parameters, nextBindings.cursor, nextBindings.display, nextBindings.lut);
        auto* nextRoot = graphics_root(nextLayout);
        auto nextPipeline = acquire_pipeline(code, target_format(), nextLayout, nextRoot);''')
    s = one(s, '        bindings = nextBindings;\n        cursor = {};', '''        bindings = nextBindings;
        nativeLayout = nextLayout;
        nativeRoot = nextRoot;
        if (shared->specializeNativeRoot)
            std::cout << "D3D12 native root: mask=" << nativeLayout.mask << " cbvs=" << nativeLayout.count
                      << " dwords=" << nativeLayout.dwords() << " lut=" << nativeLayout.lut << '\\n';
        cursor = {};''')
    s = one(s, '            bindings = nextBindings;\n            cursor = {};', '            bindings = nextBindings;\n            nativeLayout = {};\n            nativeRoot = nullptr;\n            cursor = {};')
    s = one(s, '                list->SetGraphicsRootSignature(graphics_root(bindings.lut));', '                list->SetGraphicsRootSignature(nativeRoot);')
    s = one(s, '                if (lut) list->SetGraphicsRootDescriptorTable(NativeLayout::Count, lut->gpu_handle(0));', '                if (lut) list->SetGraphicsRootDescriptorTable(nativeLayout.count, lut->gpu_handle(0));')
    s = one(s, '''                for (UINT i = 0; i < NativeLayout::Count; ++i)
                    list->SetGraphicsRootConstantBufferView(i, upload->GetGPUVirtualAddress() + NativeLayout::offset(index, static_cast<NativeLayout::Block>(i)));''', '''                const auto base = upload->GetGPUVirtualAddress();
                for (UINT i = 0; i < nativeLayout.count; ++i)
                    list->SetGraphicsRootConstantBufferView(i, base + NativeLayout::offset(index, static_cast<NativeLayout::Block>(nativeLayout.blocks[i])));''')
    return s


def build(s):
    for anchor,name,source,extra in [
        ('d3d12_native_layout_test','d3d12_specialized_root_policy_test','d3d12_specialized_root_policy_test.cpp',''),
        ('d3d12_frame_leases_test','d3d12_specialized_root_test','d3d12_specialized_root_test.cpp','            .extra_libs = &.{"d3d12"},\n'),
        ('dxc_runtime_test','d3d12_specialized_root_dxc_test','d3d12_specialized_root_test.cpp','            .flags = &.{"-DSW_DXC_EXPERIMENT"},\n            .extra_libs = &.{"d3d12"},\n')]:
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
    for path,edit in [('src/shader_source.h',dxbc),('src/dxc_reflection.h',dxil),('src/d3d12_root11.h',root11),('src/d3d12_single.h',single),('build.zig',build)]:
        before=(base/path).read_text(encoding='utf-8')
        after=edit(before)
        chunks.extend(difflib.unified_diff(before.splitlines(keepends=True),after.splitlines(keepends=True),'a/'+path,'b/'+path))
    return ''.join(chunks)


if __name__=='__main__':
    try: sys.stdout.write(generate(Path(sys.argv[1]) if len(sys.argv)>1 else Path.cwd()))
    except (OSError,ValueError) as e:
        print('Specialized root integration: '+str(e),file=sys.stderr)
        sys.exit(1)

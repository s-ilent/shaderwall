#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('integrate', ROOT/'tools/specialized_root_integrate.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
# Focused source excerpts from b56b2b6, plus the delivered root 1.1 converter.
SINGLE = '''#include "d3d12_native_layout.h"
inline ComPtr<ID3D12RootSignature> single_root(Device& gpu, bool useLut) {
    D3D12_ROOT_PARAMETER p[NativeLayout::Count + 1]{};
    for (UINT i = 0; i < NativeLayout::Count; ++i) {
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        p[i].Descriptor.ShaderRegister = NativeLayout::registers[i];
    }
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    range.BaseShaderRegister = 8;
    p[NativeLayout::Count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[NativeLayout::Count].DescriptorTable = {1, &range};
    p[NativeLayout::Count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = NativeLayout::Count + (useLut ? 1u : 0u);
    desc.pParameters = p;
    ComPtr<ID3D12RootSignature> upgraded;
    if (try_wallpaper_root11(gpu, desc, WallpaperRoot::Single, upgraded)) return upgraded;
    return make_root(gpu, desc);
}
struct AdapterGpu : Device {
    ComPtr<ID3D12RootSignature> root, lutRoot;
};
struct SingleRenderer {
    shader_source::Bindings bindings;
    ID3D12RootSignature* graphics_root(bool useLut) {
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
    }
    void reconfigure() {
                nextPipeline = acquire_pipeline(pixel, target_format(*candidate), bindings.lut);
            bindings = staged->bindings;
    }
    void install() {
            nextBindings = {b.date, b.display, b.lut, b.lutSlot, b.parameters, b.cursor, b.exposure};
        auto nextPipeline = acquire_pipeline(code, target_format(), nextBindings.lut);
        bindings = nextBindings;
        cursor = {};
    }
    void graph() {
            bindings = nextBindings;
            cursor = {};
    }
    void draw() {
                list->SetGraphicsRootSignature(graphics_root(bindings.lut));
                if (lut) list->SetGraphicsRootDescriptorTable(NativeLayout::Count, lut->gpu_handle(0));
                for (UINT i = 0; i < NativeLayout::Count; ++i)
                    list->SetGraphicsRootConstantBufferView(i, upload->GetGPUVirtualAddress() + NativeLayout::offset(index, static_cast<NativeLayout::Block>(i)));
    }
};
'''
DXBC = '''struct Bindings {
    bool parameters = false, cursor = false, exposure = false;
};
            result.date |= bind.BindPoint == 1;
'''
DXIL = '''    UINT64 requiredFlags = 0;
            b.date |= slot == 1;
'''
ROOT11 = '''        const UINT cbvs = kind == WallpaperRoot::Single ? 5u : 6u;
        if (!src.pParameters || (kind == WallpaperRoot::Single ? (src.NumParameters != 5 && src.NumParameters != 6) : src.NumParameters != 8))
            throw std::logic_error("Unexpected wallpaper root parameter count");
'''
BUILD = ''.join('        testProgram(b, target, optimize, .{\n            .name = "'+n+'",\n        });\n' for n in ('d3d12_native_layout_test','d3d12_frame_leases_test','dxc_runtime_test'))

class Integrate(unittest.TestCase):
    def test_single(self):
        s=m.single(SINGLE)
        self.assertIn('try_wallpaper_root11(gpu, desc',s)
        self.assertIn('nativeLayout = staged->nativeLayout;',s)
        self.assertIn('nativeRoot = staged->nativeRoot;',s)
        self.assertIn('nativeRoot = nullptr;\n            cursor',s)
        self.assertIn('SetGraphicsRootSignature(nativeRoot)',s)
        self.assertIn('nativeLayout.blocks[i]',s)
        self.assertIn('nativeLayout.count, lut->gpu_handle(0)',s)
        self.assertIn('layout.key()',s)
        self.assertNotIn('graphics_root(bindings.lut)',s)
        with self.assertRaises(ValueError): m.single(s)
    def test_root11(self):
        s=m.root11(ROOT11)
        self.assertIn('src.NumParameters && !src.pParameters',s)
        self.assertIn('cbvs = src.NumParameters - tables;',s)
        self.assertIn('src.NumParameters != 8',s)
        with self.assertRaises(ValueError): m.root11('changed')
    def test_patch_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);(p/'src').mkdir()
            files={'src/shader_source.h':DXBC,'src/dxc_reflection.h':DXIL,'src/d3d12_root11.h':ROOT11,'src/d3d12_single.h':SINGLE,'build.zig':BUILD}
            for name,data in files.items(): (p/name).write_text(data)
            patch=m.generate(p)
            subprocess.run(['git','init','-q'],cwd=p,check=True)
            subprocess.run(['git','apply','--check','-'],cwd=p,input=patch,text=True,check=True)
            subprocess.run(['git','apply','-'],cwd=p,input=patch,text=True,check=True)
            self.assertEqual((p/'src/d3d12_single.h').read_text(),m.single(SINGLE))
            self.assertEqual((p/'src/d3d12_root11.h').read_text(),m.root11(ROOT11))
            self.assertEqual((p/'src/shader_source.h').read_text(),m.dxbc(DXBC))
            self.assertEqual((p/'src/dxc_reflection.h').read_text(),m.dxil(DXIL))
            self.assertEqual((p/'build.zig').read_text(),m.build(BUILD))
            with self.assertRaises(ValueError): m.generate(p)
if __name__=='__main__': unittest.main()

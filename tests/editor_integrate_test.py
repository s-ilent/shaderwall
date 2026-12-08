"""Anchor fixtures, not a compile or a test against a full repo checkout."""
import importlib.util
import subprocess
import tempfile
from pathlib import Path
import unittest
import sys

SCRIPT=Path(sys.argv.pop(1)) if len(sys.argv)>1 else Path(__file__).parents[2]/'shaderwall-d3d12-stage7b-integrate.py'
spec=importlib.util.spec_from_file_location('integration',SCRIPT)
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
EDITOR='''#ifdef SW_D3D12_EDITOR_PREVIEW
#include "d3d12_preview_bridge.h"
using LivePreview = swpreview::Bridge;
inline constexpr wchar_t experimental_saver_name[] = L"ShaderWallD3D12.scr";
#else
using LivePreview = swpreview::Preview;
inline constexpr wchar_t experimental_saver_name[] = L"ShaderWall.scr";
#endif
#include "gallery_imgui.h"
struct Editor {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11ShaderResourceView* headerMark = nullptr;
    swgallery::ThumbnailCache galleryCache;
    explicit Editor(HWND w, fs::path p, bool c, ID3D11Device* d, ID3D11DeviceContext* ctx, Appearance& a) {}
    void f(){auto t=reinterpret_cast<ImTextureID>(headerMark);}
                const auto code = compile(swnative::wrap(result.source, metadata), "ps_5_0");
                result.bytecode.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
            if (preview->frame) return {static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(preview->image.Get())), true};
            if (!thumbnailShot) thumbnailShot = std::make_unique<LivePreview>(device, context);
            if(!custom)start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet");else start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet --config ");
};
struct Gui {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> rt;
    swgallery::ThumbnailCache fixtureGallery;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mark;
    void target() {
        oldTarget();
    }
    void load_mark() {
        auto* bytes=resource();
        D3D11_TEXTURE2D_DESC d{};
        d.Width = 32;
        oldMark();
    }
    void init(HWND window, bool test) {
        DXGI_SWAP_CHAIN_DESC d{};
        d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        oldInit();
        IMGUI_CHECKVERSION();
        dx = ImGui_ImplDX11_Init(dev.Get(), ctx.Get());
        if (!dx) throw std::runtime_error("ImGui DX11 init failed");
    }
    void frame(bool test){
        if(resizeW){
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            rt.Reset();
            oldResize();
        }
        appearance.update(hwnd);
        if (!mark && dev) load_mark();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        LiveThumbnailCache_unused();
        swgallery::ThumbnailCache testGallery;
            D3D11_TEXTURE2D_DESC testDesc{};
            oldTest();
            if (ImGui::BeginChild("##test-gallery")) {
                    auto tex = swgallery::lookup(testGallery, dev.Get(), entry);
            }
            editor->headerMark = mark.Get();
        auto* r = rt.Get();
        ctx->OMSetRenderTargets(1, &r, nullptr);
        oldRender();
    }
    ~Gui() {
        if (dx) ImGui_ImplDX11_Shutdown();
    }
};
void test(){
            preview_self_test(state.dev.Get(), state.ctx.Get());
            if (exportDir.empty()) library_self_test(state.dev.Get(), state.ctx.Get(), offlineTest);
            swtheme::Preferences themeCheck;
            ComPtr<ID3D11Texture2D> back, staging;
            require(state.swap->GetBuffer(0, IID_PPV_ARGS(&back)), "Hidden GUI backbuffer");
            oldReadback();
            // Exercise the actual editor layout
            Editor fixture(hwnd, probe, true, state.dev.Get(), state.ctx.Get(), state.appearance, true);
                    fixture.preview = std::make_unique<LivePreview>(state.dev.Get(), state.ctx.Get(), source);
                        ComPtr<ID3D11Texture2D> shot;
                        require(state.swap->GetBuffer(0, IID_PPV_ARGS(&shot)), "Export backbuffer");
                        oldExport();
                        const auto count = static_cast<int>(fixture.displays.size());
                        write_png(exportDir / name, sd.Width, sd.Height, static_cast<const unsigned char*>(map.pData), map.RowPitch);
                        state.ctx->Unmap(stage.Get(), 0);
            if ((a == L"--self-test" || a == L"--self-test-import") && argc == 2) {
                oldArgs();
            }
        gui = nullptr;
        DestroyWindow(hwnd);
}
'''
BUILD='''    if (has_imgui) {
        const settings_sources = sources;
        const notice = b.addInstallFileWithDir(b.path("third_party/imgui/LICENSE.txt"), .bin, "ShaderWallSettings-ImGui-LICENSE.txt");
    }
'''
SAVER='''        auto editor = shader_source::executable_dir() / L"ShaderWallSettingsD3D12.exe";
'''

class Test(unittest.TestCase):
    def test_editor(self):
        s=m.editor(EDITOR)
        self.assertIn('device->use(preview->image)',s)
        self.assertIn('native->render(ImGui::GetDrawData(),clear,!test)',s)
        self.assertIn('native_editor_self_test(*state.native)',s)
        self.assertIn('preview_self_test(state.dev.Get(), state.ctx.Get())',s)
        self.assertIn('native->capture()',s)
        depth=0
        for line in s.splitlines():
            if line.startswith('#if'): depth+=1
            if line.startswith('#endif'):depth-=1
            self.assertGreaterEqual(depth,0)
        self.assertEqual(depth,0)
    def test_build_and_saver(self):
        self.assertIn('imgui_impl_dx12.cpp',m.build(BUILD))
        self.assertIn('ShaderWallSettingsNative12DXC.exe',m.saver(SAVER))
    def test_missing_or_duplicate_anchor(self):
        for s in [EDITOR.replace('struct Gui {','struct Other {'),EDITOR+'struct Gui {']:
            with self.assertRaises(ValueError):m.editor(s)
    def test_generated_diff_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);(root/'src').mkdir()
            for path,s in [('src/settings_editor.cpp',EDITOR),('src/saver.cpp',SAVER),('build.zig',BUILD)]:
                (root/path).write_text(s)
            r=subprocess.run([sys.executable,str(SCRIPT),'--repo',d],capture_output=True,check=True)
            patch=root/'out.patch';patch.write_bytes(r.stdout)
            subprocess.run(['git','apply','--check',str(patch)],cwd=root,check=True)
            subprocess.run(['git','apply',str(patch)],cwd=root,check=True)
            self.assertEqual((root/'src/settings_editor.cpp').read_text(),m.editor(EDITOR))
            bad=subprocess.run([sys.executable,str(SCRIPT),'--repo',d],capture_output=True)
            self.assertNotEqual(bad.returncode,0);self.assertEqual(bad.stdout,b'')
if __name__=='__main__':unittest.main()

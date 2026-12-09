#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>
#include <cstring>
#include <cstddef>
#include <algorithm>
#include "pacing.h"
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
#include "hdr_output.h"
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent = nullptr;
static void check(HRESULT hr, const char* msg) {
    if (FAILED(hr)) throw std::runtime_error(msg);
}
#include "renderer.h"
#include "d3d12_preview_bridge.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_runtime.h"
#endif
static void expect(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
// Direct3D 12 preview submits DXIL, so compile the test's graph shaders with
// the pinned DXC when the experiment supplies it. The upload bridge keeps its
// Direct3D 11 DXBC path.
static std::string preview_shader(const char* source) {
#ifdef SW_DXC_EXPERIMENT
    return swdxc::runtime().compile(source, "ps_6_0");
#else
    return sw12::compile_bytes(source, "ps_5_0");
#endif
}
int main(int argc, char** argv) {
    try {
        bool hardware = false, debug = false, gbv = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--hardware")
                hardware = true;
            else if (arg == "--debug")
                debug = true;
            else if (arg == "--gpu-validation")
                gbv = debug = true;
            else
                throw std::runtime_error("Unknown preview test argument");
        }
        if (debug) {
            ComPtr<ID3D12Debug> layer;
            check(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "Debug layer unavailable");
            layer->EnableDebugLayer();
            if (gbv) {
                ComPtr<ID3D12Debug1> extended;
                check(layer.As(&extended), "GPU validation unavailable");
                extended->SetEnableGPUBasedValidation(TRUE);
            }
        }
        ComPtr<ID3D11Device> d;
        ComPtr<ID3D11DeviceContext> c;
        check(D3D11CreateDevice(nullptr, hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &c), "Preview D3D11 UI device");
        shader_source::Loaded red{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}", {}};
        std::shared_ptr<sw12::AdapterGpu> owner;
        {
            swpreview::Bridge p(d.Get(), c.Get(), red), second(d.Get(), c.Get(), red);
            owner = p.renderer->shared;
            expect(p.renderer->shared == second.renderer->shared, "Preview adapter not shared");
            expect(p.renderer->offscreen && !p.renderer->chain, "Unexpected composition chain");
            auto finish = [&](swpreview::Bridge& q) {auto deadline=Clock::now()+std::chrono::seconds(5);while(!q.complete()){if(Clock::now()>=deadline)throw std::runtime_error("Preview timeout");Sleep(1);} };
            auto pixel = [&](swpreview::Bridge& q) {expect(q.pixels.size()==320u*180*4,"Preview byte count");return std::array<unsigned char,4>{static_cast<unsigned char>(q.pixels[0]),static_cast<unsigned char>(q.pixels[1]),static_cast<unsigned char>(q.pixels[2]),static_cast<unsigned char>(q.pixels[3])}; };
            p.tick(Clock::now());
            expect(p.pending && !p.frame, "Preview prematurely published");
            finish(p);
            expect(pixel(p) == std::array<unsigned char, 4>{255, 0, 0, 255}, "Red mismatch");
            expect(!p.renderer->needs_frame(), "Static preview latch");
            red.source = "void mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}";
            expect(p.load(red), "Green load");
            p.tick(Clock::now());
            finish(p);
            expect(pixel(p) == std::array<unsigned char, 4>{0, 255, 0, 255}, "Green mismatch");
            second.tick(Clock::now());
            finish(second);
            expect(pixel(second) == std::array<unsigned char, 4>{255, 0, 0, 255}, "Independent preview mismatch");
            auto good = p.renderer->pipeline;
            red.source = "invalid shader";
            bool rejected = false;
            try {
                p.load(red);
            } catch (const std::exception&) {
                rejected = true;
            }
            expect(rejected && p.renderer->pipeline == good && p.frame == 1, "Failed load altered active preview");
            p.update_exposure(-1);
            p.tick(Clock::now());
            finish(p);
            expect(pixel(p)[1] >= 187 && pixel(p)[1] <= 189, "Linear exposure mismatch");
            // A constant-colour fixture is static because nothing it reads can change. A
            // time-independent parameterised fixture must also classify static, and an explicit
            // parameter edit must rearm the latch so the next tick renders again. Neither fixture
            // samples iTime, which is what makes them static in the first place.
            p.update_exposure(0);
            const shader_source::Loaded constant{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(0.5,0.25,0,1);}", {}};
            expect(p.load(constant), "Constant fixture load");
            p.tick(Clock::now());
            finish(p);
            // An unorm8 conversion may round 0.5 up or down depending on the implementation, so the
            // fixture checks the value within one step rather than a specific rounding.
            const auto constantPixel = pixel(p);
            const auto near8 = [](unsigned char got, int want) { return std::abs(int(got) - want) <= 1; };
            expect(near8(constantPixel[0], 128) && near8(constantPixel[1], 64) && near8(constantPixel[2], 0) && constantPixel[3] == 255, "Constant fixture mismatch");
            expect(!p.renderer->needs_frame(), "Constant fixture did not stay static");
            const shader_source::Loaded parameterised{shader_source::Kind::Hlsl,
                "// @shaderwall param float level .25 0 1 \"Level\"\nvoid mainImage(out float4 c,float2 p){c=float4(swParam_level,0,0,1);}", {}};
            expect(p.load(parameterised), "Parameterised fixture load");
            p.tick(Clock::now());
            finish(p);
            expect(!p.renderer->needs_frame(), "Parameterised fixture did not stay static");
            const auto beforeLevel = pixel(p)[0];
            p.update_parameters({{"level", 0.75f}});
            expect(p.renderer->needs_frame(), "Parameter edit did not rearm the latch");
            p.tick(Clock::now());
            finish(p);
            expect(pixel(p)[0] > beforeLevel, "Parameter edit was not rendered");
            // Validate the actual D3D11 image consumed by ImGui, not just the CPU bytes.
            D3D11_TEXTURE2D_DESC desc{};
            p.texture->GetDesc(&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> stage;
            check(d->CreateTexture2D(&desc, nullptr, &stage), "Bridge staging");
            c->CopyResource(stage.Get(), p.texture.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(c->Map(stage.Get(), 0, D3D11_MAP_READ, 0, &map), "Bridge staging map");
            bool same = true;
            for (UINT y = 0; y < 180; ++y)
                if (std::memcmp(static_cast<const char*>(map.pData) + size_t(y) * map.RowPitch, p.pixels.data() + size_t(y) * 320 * 4, 320 * 4)) same = false;
            c->Unmap(stage.Get(), 0);
            expect(same, "Bridge texture differs from readback");
            shader_source::Loaded graph{shader_source::Kind::Graph, "", {}};
            swp::Pass a, image;
            a.id = 0;
            a.width = a.height = 8;
            a.code = preview_shader("float4 main():SV_Target{return float4(1,0,1,1);}");
            image.id = 4;
            image.channels[0] = {1, 0, 0, 0};
            image.code = preview_shader("Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0));}");
            graph.graphPackage.passes = {a, image};
            graph.hasGraph = true;
            p.update_exposure(0);
            expect(p.load(graph), "Graph load");
            p.tick(Clock::now());
            finish(p);
            expect(pixel(p) == std::array<unsigned char, 4>{255, 0, 255, 255}, "Graph preview mismatch");
        }
        if (debug) {
            owner->wait(owner->signal());
            ComPtr<ID3D12InfoQueue> q;
            check(owner->device.As(&q), "Info queue");
            bool clean = true;
            for (UINT64 i = 0; i < q->GetNumStoredMessages(); ++i) {
                SIZE_T n = 0;
                check(q->GetMessage(i, nullptr, &n), "Message size");
                std::vector<std::max_align_t> storage((n + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
                auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                check(q->GetMessage(i, m, &n), "Message");
                std::cout << m->Severity << ": " << m->pDescription << '\n';
                if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) clean = false;
            }
            expect(clean, "D3D12 debug warning/error");
        }
        std::cout << "PASS: preview readback, static latch, independent outputs, rollback, exposure, graph and D3D11 upload\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

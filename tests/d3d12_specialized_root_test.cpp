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
static void check(HRESULT hr, const char* message) {
    if (FAILED(hr)) throw std::runtime_error(message);
}
#include "renderer.h"
#include "d3d12_single.h"
static void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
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
                throw std::runtime_error("Unknown specialized root test argument");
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
        // Select the same adapter for both modes; 1.1 is independently controlled.
        check(SetEnvironmentVariableW(L"SHADERWALL_D3D12_SPECIALIZED_ROOT", L"0") ? S_OK : E_FAIL, "Set reference mode");
        auto owner = std::make_shared<sw12::AdapterGpu>(nullptr, false, !hardware);
        check(SetEnvironmentVariableW(L"SHADERWALL_D3D12_SPECIALIZED_ROOT", L"1") ? S_OK : E_FAIL, "Set experiment mode");
        auto candidate = std::make_shared<sw12::AdapterGpu>(hardware ? owner->adapter.Get() : nullptr, false, !hardware);
        expect(!owner->specializeNativeRoot && candidate->specializeNativeRoot, "Mode not captured per adapter");
        if (candidate->wallpaperRoot11Requested && (!sw12::root11_serializer() || !sw12::root11_supported(*candidate))) {
            std::cout << "SKIP: Requested Root Signature 1.1 unavailable; run with ROOT11=0 separately\n";
            return 77;
        }
        unsigned compared = 0;
        {
            sw12::SingleRenderer a(nullptr, 64, 64, 64, 64, false, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer b(nullptr, 64, 64, 64, 64, false, swcolor::SurfaceFormat::SDR8, candidate, false, {}, true);
            const std::string animated = R"(// @shaderwall param float level .25 0 1 "Level"
// @shaderwall cursor
void mainImage(out float4 c,float2 p){c=float4(swParam_level,iTime,(iCursorValid!=0)?iCursor.x/iResolution.x:0,1);})";
            a.load_text(animated);
            b.load_text(animated);
            expect(a.shared->root && b.shared->root, "Expected both root signatures");
            auto draw = [&](sw12::SingleRenderer& r, uint32_t id) {
                Constants data{64, 64, 1, float(id % 16) / 16.f, 1.f / 16, id, {0, 0}};
                expect(r.slot_ready(), "Test slot unexpectedly busy");
                r.draw(data);
                r.gpu.wait(r.last);
                std::string pixels;
                expect(r.read_preview(pixels) && pixels.size() == 64u * 64 * 4, "Readback failure");
                return pixels;
            };
            auto compare = [&](uint32_t id) {
                auto x = draw(a, id), y = draw(b, id);
                expect(x == y, "Specialized root differs from baseline");
                ++compared;
                return y;
            };
            // Prove the optimized path is active, not two full roots.
            expect(a.nativeLayout.mask == 31 && a.nativeLayout.count == 5, "Reference root is not full");
            expect(b.nativeLayout.mask == 29 && b.nativeLayout.count == 4, "Animated fixture must bind b0/b3/b4/b7 only");
            auto* animatedRoot = b.nativeRoot;
            auto first = compare(0);
            auto second = compare(1);
            expect(first != second, "Animation did not change output");
            for (uint32_t i = 2; i < 32; ++i) compare(i);
            a.set_parameters({{"level", .75f}});
            b.set_parameters({{"level", .75f}});
            auto edited = compare(1);
            expect(edited != second, "Parameter edit did not change output");
            a.set_cursor({32, 16, 1, 1});
            b.set_cursor({32, 16, 1, 1});
            expect(compare(1) != edited, "Cursor edit did not change output");
            a.set_exposure(-1);
            b.set_exposure(-1);
            compare(1);
            a.set_exposure(0);
            b.set_exposure(0);
            a.set_parameters({});
            b.set_parameters({});
            a.set_cursor({});
            b.set_cursor({});
            expect(compare(1) == second, "Parameter/cursor/exposure reset mismatch");
            for (unsigned i = 0; i < 8; ++i) compare(1);
            a.load_text("void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
            b.load_text("void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
            expect(static_cast<unsigned char>(compare(1)[0]) == 255 && !b.needs_frame(), "Static replacement failed");
            expect(b.nativeLayout.mask == 16 && b.nativeLayout.count == 1, "Wrapped constant should bind only display b7");
            a.load_text(animated);
            b.load_text(animated);
            expect(compare(1) == second, "Parameter layout reload mismatch");
            expect(b.nativeRoot == animatedRoot, "Layout cache did not reuse root");
            auto compileRaw = [](const std::string& source) {
#ifdef SW_DXC_EXPERIMENT
                return swdxc::runtime().compile(source, "ps_6_0");
#else
                return sw12::compile_bytes(source, "ps_5_0");
#endif
            };
            auto raw = [&](const std::string& source, unsigned expectedMask) {
                auto code = compileRaw(source);
                a.install(code, {}, {}, false);
                b.install(code, {}, {}, false);
                expect(a.nativeLayout.count == 5 && b.nativeLayout.mask == expectedMask && !b.nativeLayout.lut, "Raw compact root mask mismatch");
                for (uint32_t i = 0; i < 8; ++i) compare(i);
            };
            raw("float4 main():SV_Target{return float4(.25,.5,.75,1);}", 0);
            expect(!b.needs_frame(), "Raw constant static latch failed");
            raw("cbuffer C:register(b0){float4 value;} float4 main():SV_Target{return float4(value.w,0,0,1);}", 1);
            // Use integer year rather than fractions of wall-clock time for parity.
            raw("cbuffer D:register(b1){float4 value;} float4 main():SV_Target{return float4(value.x/4096,0,0,1);}", 2);
            auto* dateRoot = b.nativeRoot;
            auto good = b.pipeline;
            bool rejected = false;
            try {
                b.load_text("invalid shader");
            } catch (const std::exception&) {
                rejected = true;
            }
            expect(rejected && b.pipeline == good && b.nativeRoot == dateRoot && b.nativeLayout.mask == 2, "Failed load changed layout or pipeline");
            const std::string hdr = "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(.25,.5,.1,1);}";
            a.load_text(hdr);
            b.load_text(hdr);
            compare(0);
            compare(1);
            compare(2);
            expect(a.lutBakes == 1 && b.lutBakes == 1, "Expected one LUT bake per device");
            expect(b.nativeLayout.lut && (b.nativeLayout.mask & 16), "Missing LUT/display root bindings");
            a.set_exposure(-1);
            b.set_exposure(-1);
            compare(3);
            a.set_exposure(0);
            b.set_exposure(0);
            // Exercise the graph writer through the real renderer, including the
            // independent per-pass constants for the intermediate and image.
            shader_source::Loaded graph{shader_source::Kind::Graph, "", {}};
            swp::Pass bufferPass, image;
            bufferPass.id = 0;
            bufferPass.width = bufferPass.height = 8;
            const char* bufferSource = "float4 main():SV_Target{return float4(1,0,1,1);}";
            const char* imageSource = "Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0));}";
            image.id = 4;
            image.channels[0] = {1, 0, 0, 0};
#ifdef SW_DXC_EXPERIMENT
            bufferPass.code = swdxc::runtime().compile(bufferSource, "ps_6_0");
            image.code = swdxc::runtime().compile(imageSource, "ps_6_0");
#else
            bufferPass.code = sw12::compile_bytes(bufferSource, "ps_5_0");
            image.code = sw12::compile_bytes(imageSource, "ps_5_0");
#endif
            graph.graphPackage.passes = {bufferPass, image};
            graph.hasGraph = true;
            a.load_prepared(graph);
            b.load_prepared(graph);
            for (uint32_t i = 0; i < 32; ++i) {
                auto out = compare(i);
                expect(static_cast<unsigned char>(out[0]) == 255 && static_cast<unsigned char>(out[1]) == 0 && static_cast<unsigned char>(out[2]) == 255, "Graph colour mismatch");
            }
        }
        for (auto& device : {owner, candidate}) {
            device->wait(device->signal());
            if (debug) {
                ComPtr<ID3D12InfoQueue> info;
                check(device->device.As(&info), "Info queue");
                bool clean = true;
                for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i) {
                    SIZE_T bytes = 0;
                    check(info->GetMessage(i, nullptr, &bytes), "Message size");
                    std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
                    auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                    check(info->GetMessage(i, m, &bytes), "Message");
                    std::cout << m->Severity << ": " << m->pDescription << '\n';
                    if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) clean = false;
                }
                expect(clean, "D3D12 debug warning/error");
            }
        }
        std::cout << "PASS: full/compact native root and unchanged graph image parity; " << compared << " complete image comparisons\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

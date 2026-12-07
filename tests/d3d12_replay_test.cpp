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
                throw std::runtime_error("Unknown replay test argument");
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
        auto owner = std::make_shared<sw12::AdapterGpu>(nullptr, false, !hardware);
        unsigned samples = 0;
        {
            sw12::SingleRenderer a(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer b(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            a.replayEnabled = false;
            b.replayEnabled = true;
            a.graphReplayEnabled = b.graphReplayEnabled = false;
            const std::string animated = R"(// @shaderwall param float level .25 0 1 "Level"
void mainImage(out float4 c,float2 p){c=float4(swParam_level,iTime,p.x/iResolution.x,1);})";
            a.load_text(animated);
            b.load_text(animated);
            expect(a.pipeline == b.pipeline, "Reference and replay must share PSO");
            auto drain = [&](sw12::SingleRenderer& r, uint32_t id, int phase) {
                unsigned count = 0;
                r.timing->poll(r.gpu, [&](int p, uint64_t frame, double ms) {
                    expect(p == phase && frame == id && ms >= 0, "Timestamp identity/value");
                    ++count; }, [](int, uint64_t, unsigned, double) { throw std::runtime_error("Unexpected graph timing"); });
                expect(count == 1, "Missing or duplicate timestamp");
                ++samples;
            };
            auto draw = [&](sw12::SingleRenderer& r, uint32_t id, int phase, bool consumeTiming = true) {
                Constants data{64, 64, 1, float(id % 16) / 16.f, 1.f / 16, id, {0, 0}};
                expect(r.slot_ready(), "Test slot unexpectedly busy");
                r.draw(data, phase);
                r.gpu.wait(r.last);
                std::string pixels;
                expect(r.read_preview(pixels) && pixels.size() == 64u * 64 * 4, "Readback failure");
                if (phase >= 0 && consumeTiming) drain(r, id, phase);
                return pixels;
            };
            auto compare = [&](uint32_t id, int phase) {
                auto x = draw(a, id, phase), y = draw(b, id, phase);
                expect(x == y, "Replay differs from dynamic reference");
                return y;
            };
            auto first = compare(0, -1);
            auto second = compare(1, -1);
            expect(first != second, "Mapped animation constants did not change output");
            for (uint32_t i = 2; i < 16; ++i) compare(i, -1);
            expect(b.replayRecords == 1 && b.replayHits == 15 && b.replayFallbacks == 0, "Untimed replay was not reused");
            a.set_parameters({{"level", .75f}});
            b.set_parameters({{"level", .75f}});
            expect(compare(1, -1) != second && b.replayRecords == 1, "Parameter edit did not reuse list");
            a.set_exposure(-1);
            b.set_exposure(-1);
            compare(1, -1);
            expect(b.replayRecords == 1, "Exposure edit rerecorded list");
            for (uint32_t i = 0; i < 16; ++i) compare(i, 7);
            expect(b.replayRecords == 2 && b.replayHits == 32, "Timed replay was not reused");
            // Occupy the fixed query slot without consuming its result. The next
            // submission must use the ordinary recorder and preserve both samples.
            draw(b, 20, 9, false);
            const auto oldFallback = b.replayFallbacks;
            draw(b, 21, 9, false);
            expect(b.replayFallbacks == oldFallback + 1, "Unconsumed sample did not force dynamic fallback");
            unsigned mask = 0;
            b.timing->poll(b.gpu, [&](int phase, uint64_t id, double ms) {
                expect(phase==9 && (id==20 || id==21) && ms>=0,"Fallback timestamp identity");
                mask |= 1u << (id-20); }, [](int, uint64_t, unsigned, double) {});
            expect(mask == 3, "Fallback overwrote a timing sample");
            compare(22, 9);
            const auto beforeReload = b.replayRecords;
            bool rejected = false;
            try {
                b.load_text("not HLSL");
            } catch (const std::exception&) {
                rejected = true;
            }
            expect(rejected, "Invalid replacement accepted");
            compare(23, 9);
            expect(b.replayRecords == beforeReload, "Invalid replacement invalidated valid list");
            const std::string hdr = "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(.25,.5,.1,1);}";
            a.set_exposure(0);
            b.set_exposure(0);
            a.load_text(hdr);
            b.load_text(hdr);
            // Execute the replay-enabled renderer first: the one-time LUT bake
            // must use the dynamic recorder, not become a recurring command.
            const auto beforeBake = b.replayFallbacks;
            expect(draw(b, 0, -1) == draw(a, 0, -1), "First LUT bake differs from reference");
            expect(b.replayFallbacks == beforeBake + 1 && b.lutBakes == 1, "First LUT bake did not use fallback");
            compare(1, -1);
            expect(b.replayRecords > beforeReload, "Shader/LUT change retained stale list");
            const auto hdrRecords = b.replayRecords;
            compare(2, -1);
            expect(b.replayRecords == hdrRecords && b.lutBakes == 1, "Baked LUT did not replay");
            shader_source::Loaded graph{shader_source::Kind::Graph, "", {}};
            swp::Pass pass, image;
            pass.id = 0;
            pass.width = pass.height = 8;
            const char* bufferSource = "float4 main():SV_Target{return float4(1,0,1,1);}";
            const char* imageSource = "Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0));}";
            image.id = 4;
            image.channels[0] = {1, 0, 0, 0};
#ifdef SW_DXC_EXPERIMENT
            pass.code = swdxc::runtime().compile(bufferSource, "ps_6_0");
            image.code = swdxc::runtime().compile(imageSource, "ps_6_0");
#else
            pass.code = sw12::compile_bytes(bufferSource, "ps_5_0");
            image.code = sw12::compile_bytes(imageSource, "ps_5_0");
#endif
            graph.graphPackage.passes = {pass, image};
            graph.hasGraph = true;
            a.load_prepared(graph);
            b.load_prepared(graph);
            const auto beforeGraph = b.replayFallbacks;
            compare(0, -1);
            compare(1, -1);
            expect(b.replayFallbacks == beforeGraph + 2 && b.replayRecords == hdrRecords, "Graph unexpectedly used single-pass replay");
            // Non-history graph: a single offscreen slot can replay every frame.
            b.graphReplayEnabled = true;
            a.load_prepared(graph);
            b.load_prepared(graph);
            for (uint32_t i = 0; i < 8; ++i) compare(i, -1);
            expect(b.graphReplayFallbacks == 1 && b.graphReplayRecords == 1 && b.graphReplayHits == 6,
                "Graph replay initialization or cache hits wrong");
            // New graph with self feedback: one offscreen slot alternates parity,
            // so every eligible execution must record, never reuse the wrong target.
            graph.graphPackage.passes[0].channels[0] = {1, 0, 0, 0};
            const char* feedback = "Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0))*.5+float4(.125,0,0,.5);}";
#ifdef SW_DXC_EXPERIMENT
            graph.graphPackage.passes[0].code = swdxc::runtime().compile(feedback, "ps_6_0");
#else
            graph.graphPackage.passes[0].code = sw12::compile_bytes(feedback, "ps_5_0");
#endif
            a.load_prepared(graph);
            b.load_prepared(graph);
            for (uint32_t i = 0; i < 8; ++i) compare(i, -1);
            expect(b.graphReplayHits == 6 && b.graphReplayRecords == 8 && b.graphReplayFallbacks == 2,
                "Feedback parity mismatch reused a stale list");
            a.load_text("void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
            b.load_text("void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
            compare(0, -1);
            expect(!b.needs_frame(), "Static cadence not retained");
            expect(!a.timing->pending() && !b.timing->pending() && !a.timing->rejected && !b.timing->rejected && !a.timing->skipped && !b.timing->skipped, "Timing samples lost");
            std::cout << "Replay records=" << b.replayRecords << " hits=" << b.replayHits << " fallback=" << b.replayFallbacks << '\n';
        }
        // Independent outputs sharing the same queue. Offscreen readback makes
        // image comparison deterministic; the production scheduler only batches desktops.
        {
            sw12::SingleRenderer a(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer b(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer reference(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            a.replayEnabled = b.replayEnabled = true;
            reference.replayEnabled = false;
            const std::string source = "void mainImage(out float4 c,float2 p){c=float4(iTime,p.x/iResolution.x,0,1);}";
            for (auto* r : {&a, &b, &reference}) r->load_text(source);
            auto read = [](sw12::SingleRenderer& r, uint32_t frame, bool consume = true) {
                r.gpu.wait(r.last);
                std::string pixels;
                expect(r.read_preview(pixels), "Batch readback");
                if (consume) {
                    unsigned samples = 0;
                    r.timing->poll(r.gpu, [&](int phase, uint64_t id, double ms) {
                        expect(phase == 7 && id == frame && ms >= 0, "Batch timestamp identity"); ++samples; }, [](int, uint64_t, unsigned, double) {});
                    expect(samples == 1, "Batch timestamp count");
                }
                return pixels;
            };
            Constants zero{64, 64, 1, 0, 0, 0, {0, 0}};
            for (auto* r : {&a, &b}) {
                r->draw(zero, 7);
                read(*r, 0);
            }
            for (uint32_t frame = 1; frame <= 8; ++frame) {
                Constants x{64, 64, 1, float(frame) / 16, .0625f, frame, {0, 0}};
                Constants y{64, 64, 1, float(frame + 4) / 16, .0625f, frame, {0, 0}};
                std::array<sw12::SingleRenderer::BatchItem, 2> items{{{&a, x, 7}, {&b, y, 7}}};
                expect(a.batch_candidate(7) && b.batch_candidate(7), "Batch candidate missing");
                if (frame == 1) {
                    auto invalid = items;
                    invalid[1].renderer = &a;
                    bool rejected = false;
                    try {
                        sw12::SingleRenderer::submit_batch(invalid, 2);
                    } catch (const std::logic_error&) {
                        rejected = true;
                    }
                    expect(rejected && a.replayHits == 0, "Duplicate batch accepted");
                }
                sw12::SingleRenderer::submit_batch(items, 2);
                expect(a.last == b.last && a.last != 0, "Batch fence differs");
                a.present_batch_item();
                b.present_batch_item();
                auto pa = read(a, frame, false), pb = read(b, frame, false);
                expect(!a.batch_candidate(7) && !b.batch_candidate(7), "Unconsumed batch timestamp reused");
                for (auto* r : {&a, &b}) {
                    unsigned n = 0;
                    r->timing->poll(r->gpu, [&](int phase, uint64_t id, double ms) {expect(phase == 7 && id == frame && ms >= 0, "Batch timing"); ++n; }, [](int, uint64_t, unsigned, double) {});
                    expect(n == 1, "Batch timing missing");
                }
                reference.draw(x, 7);
                expect(read(reference, frame) == pa, "Batch A image differs");
                reference.draw(y, 7);
                expect(read(reference, frame) == pb, "Batch B image differs");
            }
            expect(a.replayHits == 8 && b.replayHits == 8 && a.replayRecords == 1 && b.replayRecords == 1, "Batch replay counters");
            std::cout << "PASS: 8 two-output batches, 16 images and timing samples\n";
        }
        owner->wait(owner->signal());
        if (debug) {
            ComPtr<ID3D12InfoQueue> info;
            check(owner->device.As(&info), "Info queue");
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
        std::cout << "PASS: native replay byte parity, dynamic constants, timing fallback, rollback, HDR LUT, static cadence; " << samples << " consumed timestamps\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

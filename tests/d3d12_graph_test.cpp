#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <iostream>
#include <cmath>
#include "d3d12_graph.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_runtime.h"
#endif
using sw12::ComPtr;
using sw12::require;
namespace {
constexpr UINT side = 8;
void expect(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
// Direct3D 12 graphs submit DXIL, so the exact D3D12 test compiles its own
// shaders with the same pinned compiler when the experiment supplies it. The
// Direct3D 11 reference keeps the FXC/DXBC variant of the same source.
std::string shader_model6(const std::string& source, const char* stage) {
#ifdef SW_DXC_EXPERIMENT
    return swdxc::runtime().compile(source, std::string(stage) + "_6_0");
#else
    (void)source;
    (void)stage;
    throw std::runtime_error("Direct3D 12 exact test requires the DXC runtime");
#endif
}
std::string shader(const char* body, bool dxil) {
    const std::string source = std::string(R"(
cbuffer Frame : register(b0) { float3 iResolution; float iTime; float dt; uint iFrame; float2 pad; };
cbuffer Channels : register(b2) { float4 channelTime; float4 resolution[4]; };
Texture2D<float4> A : register(t3); SamplerState sa : register(s3);
Texture2D<float4> B : register(t4); SamplerState sb : register(s4);
)") + body;
    return dxil ? shader_model6(source, "ps") : sw12::compile_bytes(source, "ps_5_0");
}
swp::Package package(bool dxil) {
    swp::Package p;
    swp::Pass a, b, image;
    a.id = 0;
    a.width = a.height = side;
    a.channels[0] = {1, 0, 0, 0};
    a.channels[1] = {1, 1, 0, 0};
    a.code = shader("float4 main(float4 p:SV_Position):SV_Target { return A.Load(int3(0,0,0))+B.Load(int3(0,0,0))+1; }", dxil);
    b.id = 1;
    b.width = b.height = side;
    b.channels[0] = {1, 0, 0, 0};
    b.code = shader("float4 main(float4 p:SV_Position):SV_Target { return A.Load(int3(0,0,0))*2; }", dxil);
    image.id = 4;
    image.channels[0] = {1, 0, 2, 0};
    image.channels[1] = {1, 1, 0, 0};
    image.code = shader("float4 main(float4 p:SV_Position):SV_Target { return float4(A.SampleLevel(sa,float2(.5,.5),2).r,B.Load(int3(0,0,0)).r,channelTime.x,iFrame); }", dxil);
    p.passes = {a, b, image};
    return p;
}
// A tiny uncompressed 24-bit BMP, all four pixels red. WIC is the same
// asset decoder used by production. The two declared assets are identical.
std::string red_bmp() {
    std::string bytes(70, '\0');
    auto u16 = [&](size_t at, unsigned n) { for (unsigned i = 0; i < 2; ++i) bytes[at + i] = char(n >> (8 * i)); };
    auto u32 = [&](size_t at, unsigned n) { for (unsigned i = 0; i < 4; ++i) bytes[at + i] = char(n >> (8 * i)); };
    bytes[0] = 'B';
    bytes[1] = 'M';
    u32(2, 70);
    u32(10, 54);
    u32(14, 40);
    u32(18, 2);
    u32(22, 2);
    u16(26, 1);
    u16(28, 24);
    u32(34, 16);
    for (unsigned y = 0; y < 2; ++y)
        for (unsigned x = 0; x < 2; ++x) bytes[54 + y * 8 + x * 3 + 2] = char(255);
    return bytes;
}
void shared_graphs(sw12::Device& gpu, const std::string& vs) {
    sw12::GraphShared shared;
    auto p = package(true);
    p.assets = {{2, 2, {red_bmp()}}, {2, 2, {red_bmp()}}};
    auto& image = p.passes.back();
    image.channels[2] = {2, 0, 2, 0};
    image.channels[3] = {2, 1, 2, 0};
    image.code = shader(R"(
Texture2D<float4> asset0 : register(t5); SamplerState sc : register(s5);
Texture2D<float4> asset1 : register(t6); SamplerState sd : register(s6);
float4 main(float4 p:SV_Position):SV_Target {
    return float4(A.SampleLevel(sa,float2(.5,.5),2).r+asset0.SampleLevel(sc,float2(.5,.5),1).r+asset1.SampleLevel(sd,float2(.5,.5),1).r,
        B.Load(int3(0,0,0)).r,channelTime.x,iFrame);
})",
        true);
    sw12::Graph12 a(gpu, side, side, p, vs, DXGI_FORMAT_R32G32B32A32_FLOAT, &shared);
    sw12::Graph12 b(gpu, side, side, p, vs, DXGI_FORMAT_R32G32B32A32_FLOAT, &shared);
    expect(shared.assets.count() == 1 && shared.assets.hit_count() == 3, "Immutable assets not shared");
    expect(shared.pipelines.count() == 3 && shared.pipelines.hit_count() == 3, "Graph PSOs not shared");
    struct Output {
        sw12::GraphTexture image;
        sw12::Frame command;
        ComPtr<ID3D12Resource> read;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT64 bytes = 0;
        unsigned frame = 0;
        float a = 0, b = 0;
        explicit Output(sw12::Device& gpu) : image(gpu, side, side, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, false, false), command(gpu) {
            const auto desc = image.texture->GetDesc();
            gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &bytes);
            read = sw12::buffer(gpu, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        }
        uint64_t submit(sw12::Device& gpu, sw12::Graph12& graph, float origin) {
            expect(command.begin(gpu), "Shared output frame still busy");
            auto* list = command.list.Get();
            graph.initialize(list);
            if (frame) sw12::transition(list, image.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            swgraph::Frame input{float(side), float(side), 1, origin + float(frame) * .25f, .25f, frame, {0, 0}};
            graph.record(list, frame % 2, input, image.rtv.cpu(0), swcolor::shader_info(swcolor::preview_display()), {}, {}, nullptr);
            sw12::transition(list, image.texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
            src.pResource = image.texture.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.pResource = read.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = fp;
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            const auto fence = command.submit(gpu);
            graph.submitted(fence);
            return fence;
        }
        void check_result(sw12::Device& gpu, sw12::Graph12& graph) {
            graph.collect(gpu.completed());
            a = a + b + 1;
            b = a * 2;
            const float expected[]{a + 2, b, float(frame) * .25f, float(frame)};
            const D3D12_RANGE range{0, static_cast<SIZE_T>(bytes)}, noWrite{0, 0};
            void* raw = nullptr;
            require(read->Map(0, &range, &raw), "Shared output readback");
            bool match = true;
            for (UINT y = 0; y < side; ++y)
                for (UINT x = 0; x < side; ++x)
                    for (UINT c = 0; c < 4; ++c) {
                        float v;
                        std::memcpy(&v, static_cast<const unsigned char*>(raw) + fp.Offset + UINT64(y) * fp.Footprint.RowPitch + x * 16 + c * 4, 4);
                        match &= v == expected[c];
                    }
            read->Unmap(0, &noWrite);
            expect(match, "Shared graph asset, feedback or time mismatch");
            ++frame;
        }
    };
    Output first(gpu), second(gpu);
    for (unsigned i = 0; i < 6; ++i) {
        auto fence = first.submit(gpu, a, 5.f);
        // Submit B before waiting for A, exercising reuse of an asset whose
        // initial upload has been queued, but may not have completed.
        if (i % 2 == 0) {
            auto next = second.submit(gpu, b, 12.f);
            expect(next > fence, "Nonmonotonic shared queue timeline");
            fence = next;
        }
        gpu.wait(fence);
        first.check_result(gpu, a);
        if (i % 2 == 0) second.check_result(gpu, b);
    }
    expect(first.frame == 6 && second.frame == 3, "Shared graph cadence mismatch");
    std::cout << "D3D12 shared graph PASS: 2 independent graphs, 9 frames, 2304 component comparisons, shared PSOs and sRGB mipmapped asset\n";
}
void debug_errors(sw12::Device& gpu) {
    ComPtr<ID3D12InfoQueue> q;
    require(gpu.device.As(&q), "Graph debug queue");
    for (UINT64 i = 0; i < q->GetNumStoredMessages(); ++i) {
        SIZE_T n = 0;
        require(q->GetMessage(i, nullptr, &n), "Graph debug size");
        std::vector<std::max_align_t> storage((n + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        require(q->GetMessage(i, m, &n), "Graph debug message");
        expect(m->Severity > D3D12_MESSAGE_SEVERITY_WARNING, m->pDescription);
    }
}
}
int main(int argc, char** argv) {
    try {
        bool hardware = false, debug = false, replay = false, gbv = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--hardware")
                hardware = true;
            else if (arg == "--debug")
                debug = true;
            else if (arg == "--graph-replay")
                replay = true;
            else if (arg == "--gpu-validation")
                gbv = debug = true;
            else
                throw std::runtime_error("Unknown graph test option");
        }
        if (gbv) {
            ComPtr<ID3D12Debug> layer;
            require(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "Graph debug layer");
            layer->EnableDebugLayer();
            ComPtr<ID3D12Debug1> extended;
            require(layer.As(&extended), "Graph GPU validation");
            extended->SetEnableGPUBasedValidation(TRUE);
        }
        sw12::Device gpu(nullptr, !hardware, debug && !gbv);
        auto p = package(false);
        auto p12 = package(true);
        auto vsCode = sw12::compile_bytes(swnative::vertexSource, "vs_5_0");
        auto vsDxil = shader_model6(swnative::vertexSource, "vs");
        sw12::Graph12 graph(gpu, side, side, p12, vsDxil, DXGI_FORMAT_R32G32B32A32_FLOAT);
        sw12::GraphTexture output(gpu, side, side, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, false, false);
        const auto desc = output.texture->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT rows = 0;
        UINT64 rowBytes = 0, total = 0;
        gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &rows, &rowBytes, &total);
        auto readback = sw12::buffer(gpu, total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        std::array<std::unique_ptr<sw12::Frame>, 2> commands{
            std::make_unique<sw12::Frame>(gpu), std::make_unique<sw12::Frame>(gpu)};
        std::array<bool, 2> cached{};
        unsigned replayHits = 0;
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
        require(D3D11CreateDevice(hardware ? gpu.adapter.Get() : nullptr, hardware ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "D3D11 graph reference device");
        ComPtr<ID3D11VertexShader> vs;
        require(dev->CreateVertexShader(vsCode.data(), vsCode.size(), nullptr, &vs), "D3D11 graph vertex shader");
        swgraph::Graph reference(dev.Get(), ctx.Get(), side, side, p);
        D3D11_TEXTURE2D_DESC d{};
        d.Width = d.Height = side;
        d.ArraySize = d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> image, staging;
        ComPtr<ID3D11RenderTargetView> view;
        require(dev->CreateTexture2D(&d, nullptr, &image), "D3D11 image");
        require(dev->CreateRenderTargetView(image.Get(), nullptr, &view), "D3D11 image RTV");
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        require(dev->CreateTexture2D(&d, nullptr, &staging), "D3D11 image staging");
        sw12::Timing timing(gpu);
        expect(timing.valid, "Graph timestamps unavailable");
        unsigned timedFrames = 0, timedPasses = 0;
        const auto display = swcolor::shader_info(swcolor::preview_display());
        float a = 0, b = 0;
        for (UINT f = 0; f < 6; ++f) {
            a = a + b + 1;
            b = a * 2;
            const float expected[4]{a, b, float(f) * .25f, float(f)};
            swgraph::Frame data{float(side), float(side), 1, 5 + float(f) * .25f, .25f, f, {0, 0}};
            reference.draw(data, vs.Get(), view.Get());
            ctx->CopyResource(staging.Get(), image.Get());
            D3D11_MAPPED_SUBRESOURCE r11{};
            require(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &r11), "D3D11 graph readback");
            std::vector<float> pixels11(side * side * 4);
            for (UINT y = 0; y < side; ++y) std::memcpy(pixels11.data() + size_t(y) * side * 4, static_cast<const unsigned char*>(r11.pData) + size_t(y) * r11.RowPitch, side * 16);
            ctx->Unmap(staging.Get(), 0);
            const UINT slot = f % 2;
            auto& cmd = *commands[slot];
            const bool hit = replay && cached[slot];
            int query = -1;
            if (hit) {
                expect(gpu.completed() >= cmd.last && graph.replay_parity() == slot, "Graph replay parity/fence");
                graph.refresh_replay(slot, data, display, {}, {});
                timing.resume_fixed(slot, graph.replay_pass_mask());
                query = static_cast<int>(slot);
            } else {
                expect(cmd.begin(gpu), "Graph command slot");
                auto* list = cmd.list.Get();
                graph.initialize(list);
                if (f) sw12::transition(list, output.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                query = replay ? timing.start_fixed(list, slot) : timing.start(list);
                expect(query >= 0, "Graph query slot");
                graph.record(list, f % 2, data, output.rtv.cpu(0), display, {}, {}, nullptr, &timing, query);
                timing.end(list, query);
                sw12::transition(list, output.texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
                src.pResource = output.texture.Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.pResource = readback.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint = fp;
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            } // recording
            const auto fence = hit ? cmd.replay(gpu) : cmd.submit(gpu);
            if (hit) ++replayHits;
            // Frame zero includes initialization and is never reusable.
            if (replay && f) cached[slot] = true;
            graph.submitted(fence);
            timing.submitted(query, fence, f, 0);
            gpu.wait(fence);
            graph.collect(gpu.completed());
            timing.poll(gpu, [&](int, uint64_t, double) { ++timedFrames; }, [&](int, uint64_t, unsigned, double) { ++timedPasses; });
            const D3D12_RANGE read{0, static_cast<SIZE_T>(total)}, noWrite{0, 0};
            void* raw = nullptr;
            require(readback->Map(0, &read, &raw), "D3D12 graph readback");
            bool match = true;
            for (UINT y = 0; y < side; ++y)
                for (UINT x = 0; x < side; ++x)
                    for (UINT c = 0; c < 4; ++c) {
                        float v;
                        std::memcpy(&v, static_cast<const unsigned char*>(raw) + fp.Offset + UINT64(y) * fp.Footprint.RowPitch + x * 16 + c * 4, 4);
                        const auto ref = pixels11[(size_t(y) * side + x) * 4 + c];
                        match &= std::isfinite(v) && v == ref && v == expected[c];
                    }
            readback->Unmap(0, &noWrite);
            expect(match, "Graph feedback/mip/channel time mismatch");
        }
        expect(timedFrames == 6 && timedPasses == 18 && timing.rejected == 0, "Graph timestamps missing");
        if (replay) expect(replayHits == 3, "Expected three feedback replay hits");
        shared_graphs(gpu, vsDxil);
        if (debug) debug_errors(gpu);
        std::cout << "D3D12 graph PASS: 6 frames, self/later feedback, current earlier pass, mip sampling, channel time, 1536 component comparisons, 18 pass timings\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

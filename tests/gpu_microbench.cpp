#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "d3d12_device.h"
#include "native_shader.h"
#ifdef SW_MICROBENCH_DXC
#include "dxc_runtime.h"
#endif
#include <algorithm>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

// Standalone offscreen microbenchmark. No swapchain, composition, controller or desktop state.
namespace {

struct Options {
    std::string api = "d3d12";
    std::string compiler = "fxc";
    std::string workload = "triangle";
    std::string shader = "build\\bin\\shaders\\aurora.hlsl";
    UINT width = 1920, height = 1080;
    UINT frames = 120, draws = 1;
    double fps = 20.0;
    bool debug = false;
};

struct Stats {
    std::vector<double> cpuUs, gpuMs;
    static double median(std::vector<double> v) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    }
    static double p95(std::vector<double> v) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, (size_t)(v.size() * .95))];
    }
    static double mean(const std::vector<double>& v) {
        if (v.empty()) return 0;
        double t = 0;
        for (double x : v) t += x;
        return t / v.size();
    }
};

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read shader: " + path);
    return {std::istreambuf_iterator<char>(f), {}};
}

// One HLSL header for every synthetic workload so the constant layout is identical across APIs.
std::string source(Options& o) {
    const std::string tail = "\nfloat4 main(float4 p: SV_Position) : SV_Target {\n";
    if (o.workload == "empty" || o.workload == "clear") return std::string(swnative::header) + "float4 main(float4 p: SV_Position) : SV_Target { return 0; }\n";
    if (o.workload == "triangle") return std::string(swnative::header) + "float4 main(float4 p: SV_Position) : SV_Target { return float4(1,0,1,1); }\n";
    if (o.workload == "arithmetic")
        return std::string(swnative::header) + R"(
float4 main(float4 p: SV_Position) : SV_Target {
    float3 c = float3(p.x * 1e-3, p.y * 1e-3, iTime);
    for (int i = 0; i < 64; ++i) c = frac(sin(c * 1.0001 + float(i)) * 43758.5453);
    return float4(c, 1);
}
)";
    if (o.workload == "cbheavy")
        return std::string(swnative::header) + R"(
float4 main(float4 p: SV_Position) : SV_Target {
    float3 c = 0;
    for (int i = 0; i < 16; ++i) {
        c += iResolution * 0.001;
        c += iDisplay.whiteNits * 0.001;
        c += float(iTimeDelta) * 0.001;
        c += float(iFrame) * 0.0001;
        c += iDisplay.headroom * 0.001;
        c += iDisplay.peakNits * 0.001;
    }
    return float4(frac(c), 1);
}
)";
    if (o.workload == "aurora") return swnative::wrap(readFile(o.shader));
    throw std::runtime_error("Unknown workload: " + o.workload);
}

struct Bytecode {
    std::string bytes;
    uint64_t hash = 1469598103934665603ull;
    void seal() {
        for (unsigned char c : bytes) hash = (hash ^ c) * 1099511628211ull;
    }
};

Bytecode compileFxc(const std::string& src, const char* profile = "ps_5_0") {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "main", profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    if (FAILED(hr)) throw std::runtime_error("FXC compile failed");
    Bytecode out{std::string(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize())};
    out.seal();
    return out;
}

Bytecode compileDxc(const std::string& src, const char* profile = "ps_6_0") {
#ifdef SW_MICROBENCH_DXC
    // The DXC runtime returns the container as a string, matching the renderer's use.
    Bytecode out{swdxc::runtime().compile(src, profile)};
    out.seal();
    return out;
#else
    (void)src;
    throw std::runtime_error("DXC support not built (configure with -Ddxc-experiment=true)");
#endif
}

struct Pixel {
    float whiteNits = 160, peakNits = 1000, headroom = 6.25f;
    UINT hdr = 0, preview = 0, encoding = 0, lutDomain = 0, exposureBits = 0;
};
struct FrameData {
    float w, h, z, t, dt;
    UINT32 frame;
    float pad[2];
};
static_assert(sizeof(Pixel) == 32);
static_assert(sizeof(FrameData) == 32);

// ---------------------------------------------------------------- D3D11
int runD3D11(const Options& o, const Bytecode& vs, const Bytecode& ps) {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, o.debug ? D3D11_CREATE_DEVICE_DEBUG : 0, nullptr, 0, D3D11_SDK_VERSION, &dev, &level, &ctx)))
        throw std::runtime_error("D3D11 device");
    ComPtr<ID3D11VertexShader> vsObj;
    ComPtr<ID3D11PixelShader> psObj;
    if (FAILED(dev->CreateVertexShader(vs.bytes.data(), vs.bytes.size(), nullptr, &vsObj))) throw std::runtime_error("D3D11 vertex shader");
    if (FAILED(dev->CreatePixelShader(ps.bytes.data(), ps.bytes.size(), nullptr, &psObj))) throw std::runtime_error("D3D11 pixel shader");
    D3D11_TEXTURE2D_DESC td{};
    td.Width = o.width;
    td.Height = o.height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &target))) throw std::runtime_error("D3D11 target");
    ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(dev->CreateRenderTargetView(target.Get(), nullptr, &rtv))) throw std::runtime_error("D3D11 rtv");
    auto makeBuffer = [&](UINT bytes) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = bytes;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> buf;
        if (FAILED(dev->CreateBuffer(&bd, nullptr, &buf))) throw std::runtime_error("D3D11 cbuffer");
        return buf;
    };
    // Same registers and sizes as the renderer's native layout. b3 must hold the whole parameter
    // block because a parameterised shader reads it.
    struct Bound {
        UINT reg;
        ComPtr<ID3D11Buffer> buf;
    };
    std::vector<Bound> cbs{{0, makeBuffer(32)}, {1, makeBuffer(16)}, {3, makeBuffer(256)}, {4, makeBuffer(16)}, {7, makeBuffer(32)}};
    auto* frameBuf = cbs[0].buf.Get();
    auto* pixelBuf = cbs[4].buf.Get();
    D3D11_QUERY_DESC qd{};
    qd.Query = D3D11_QUERY_TIMESTAMP;
    // Each in-flight frame needs its own disjoint query; one shared object would be overwritten.
    struct Sample {
        ComPtr<ID3D11Query> disc, t0, t1;
    };
    std::vector<Sample> samples;
    Stats stats;
    const auto start = Clock::now();
    const float clear[4]{0, 0, 0, 1};
    D3D11_VIEWPORT vp{0, 0, float(o.width), float(o.height), 0, 1};
    for (UINT f = 0; f < o.frames; ++f) {
        if (o.fps > 0) {
            const auto due = start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(f / o.fps));
            std::this_thread::sleep_until(due);
        }
        FrameData fd{float(o.width), float(o.height), 1, float(f) / float(o.fps > 0 ? o.fps : 60), 1.0f / float(o.fps > 0 ? o.fps : 60), f, {}};
        Pixel px{};
        px.encoding = 0;
        ctx->UpdateSubresource(frameBuf, 0, nullptr, &fd, 0, 0);
        ctx->UpdateSubresource(pixelBuf, 0, nullptr, &px, 0, 0);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vsObj.Get(), nullptr, 0);
        ctx->PSSetShader(psObj.Get(), nullptr, 0);
        for (auto& b : cbs) ctx->PSSetConstantBuffers(b.reg, 1, b.buf.GetAddressOf());
        ctx->RSSetViewports(1, &vp);
        ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        Sample s;
        if (o.workload == "clear") {
            ctx->ClearRenderTargetView(rtv.Get(), clear);
        } else if (o.workload != "empty") {
            D3D11_QUERY_DESC dj{};
            dj.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            dev->CreateQuery(&dj, &s.disc);
            dev->CreateQuery(&qd, &s.t0);
            dev->CreateQuery(&qd, &s.t1);
            ctx->Begin(s.disc.Get());
            ctx->End(s.t0.Get());
            for (UINT d = 0; d < o.draws; ++d) ctx->Draw(3, 0);
            ctx->End(s.t1.Get());
            ctx->End(s.disc.Get());
        }
        const auto cpuStart = Clock::now();
        ctx->Flush();
        stats.cpuUs.push_back(std::chrono::duration<double, std::micro>(Clock::now() - cpuStart).count());
        if (s.t0) samples.push_back(std::move(s));
        // Collect any completed samples.
        for (auto it = samples.begin(); it != samples.end();) {
            UINT64 t[2]{};
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
            if (ctx->GetData(it->disc.Get(), &dj, sizeof(dj), 0) != S_OK || ctx->GetData(it->t0.Get(), &t[0], sizeof(t[0]), 0) != S_OK || ctx->GetData(it->t1.Get(), &t[1], sizeof(t[1]), 0) != S_OK) {
                ++it;
                continue;
            }
            if (!dj.Disjoint && t[1] > t[0] && dj.Frequency) stats.gpuMs.push_back(double(t[1] - t[0]) * 1000.0 / double(dj.Frequency));
            it = samples.erase(it);
        }
    }
    for (auto& it : samples) {
        UINT64 t[2]{};
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        while (ctx->GetData(it.disc.Get(), &dj, sizeof(dj), 0) == S_FALSE) Sleep(0);
        while (ctx->GetData(it.t0.Get(), &t[0], sizeof(t[0]), 0) == S_FALSE) Sleep(0);
        while (ctx->GetData(it.t1.Get(), &t[1], sizeof(t[1]), 0) == S_FALSE) Sleep(0);
        if (!dj.Disjoint && t[1] > t[0] && dj.Frequency) stats.gpuMs.push_back(double(t[1] - t[0]) * 1000.0 / double(dj.Frequency));
    }
    printf("{\"api\":\"d3d11\",\"compiler\":\"fxc\",\"workload\":\"%s\",\"width\":%u,\"height\":%u,\"frames\":%u,\"draws\":%u,\"fps\":%.1f,\"vs_bytes\":%zu,\"ps_bytes\":%zu,\"ps_hash\":\"%016llx\",\"cpu_submit_us_mean\":%.3f,\"cpu_submit_us_p50\":%.3f,\"cpu_submit_us_p95\":%.3f,\"gpu_ms_mean\":%.4f,\"gpu_ms_p50\":%.4f,\"gpu_ms_p95\":%.4f,\"gpu_samples\":%zu}\n",
        o.workload.c_str(), o.width, o.height, o.frames, o.draws, o.fps, vs.bytes.size(), ps.bytes.size(), (unsigned long long)ps.hash, Stats::mean(stats.cpuUs), Stats::median(stats.cpuUs), Stats::p95(stats.cpuUs), Stats::mean(stats.gpuMs), Stats::median(stats.gpuMs), Stats::p95(stats.gpuMs), stats.gpuMs.size());
    return 0;
}

// ---------------------------------------------------------------- D3D12
int runD3D12(const Options& o, const Bytecode& vs, const Bytecode& ps) {
    sw12::Device gpu(nullptr, false, o.debug);
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(gpu.adapter->GetDesc1(&desc))) throw std::runtime_error("adapter description");
    // The renderer's native layout: b0 frame, b1 date, b3 parameters, b4 cursor, b7 display.
    // Every workload uses the same registers so the comparison is like for like.
    static constexpr UINT registers[5]{0, 1, 3, 4, 7};
    static constexpr UINT blockBytes = 256;
    D3D12_ROOT_PARAMETER params[5]{};
    for (UINT i = 0; i < 5; ++i) {
        params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[i].Descriptor.ShaderRegister = registers[i];
    }
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 5;
    rs.pParameters = params;
    ComPtr<ID3DBlob> blob, errors;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors))) throw std::runtime_error("root serialization");
    ComPtr<ID3D12RootSignature> root;
    if (FAILED(gpu.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)))) throw std::runtime_error("root signature");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root.Get();
    p.VS = {vs.bytes.data(), vs.bytes.size()};
    p.PS = {ps.bytes.data(), ps.bytes.size()};
    auto& rt = p.BlendState.RenderTarget[0];
    rt.SrcBlend = rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D12_BLEND_ZERO;
    rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = 1;
    p.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    p.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> pso;
    if (FAILED(gpu.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)))) throw std::runtime_error("PSO");
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = o.width;
    td.Height = o.height;
    td.DepthOrArraySize = td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<ID3D12Resource> target;
    if (FAILED(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, IID_PPV_ARGS(&target)))) throw std::runtime_error("target");
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    if (FAILED(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvHeap)))) throw std::runtime_error("rtv heap");
    auto view = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    gpu.device->CreateRenderTargetView(target.Get(), nullptr, view);
    // One upload buffer, b0 at offset 0 and b7 at 256, both 256-aligned.
    D3D12_HEAP_PROPERTIES up{};
    up.Type = D3D12_HEAP_TYPE_UPLOAD;
    up.CreationNodeMask = up.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = blockBytes * 5;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload;
    if (FAILED(gpu.device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)))) throw std::runtime_error("upload");
    void* mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    if (FAILED(upload->Map(0, &noRead, &mapped))) throw std::runtime_error("map");
    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = 2 * 64;
    ComPtr<ID3D12QueryHeap> queries;
    if (FAILED(gpu.device->CreateQueryHeap(&qh, IID_PPV_ARGS(&queries)))) throw std::runtime_error("query heap");
    D3D12_HEAP_PROPERTIES rp{};
    rp.Type = D3D12_HEAP_TYPE_READBACK;
    rp.CreationNodeMask = rp.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC rb{};
    rb.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rb.Width = 8 * 64;
    rb.Height = rb.DepthOrArraySize = rb.MipLevels = 1;
    rb.SampleDesc.Count = 1;
    rb.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> readback;
    if (FAILED(gpu.device->CreateCommittedResource(&rp, D3D12_HEAP_FLAG_NONE, &rb, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)))) throw std::runtime_error("readback");
    UINT64 freq = 0;
    if (FAILED(gpu.queue->GetTimestampFrequency(&freq)) || !freq) throw std::runtime_error("timestamp frequency");
    Stats stats;
    const float black[4]{0, 0, 0, 1};
    sw12::Frame frame(gpu);
    struct Pending {
        UINT64 fence;
        UINT slot;
    };
    std::deque<Pending> pending;
    const bool timed = o.workload != "clear" && o.workload != "empty";
    // A slot is only read after the fence covering its submission completes, and each is consumed
    // once, so no sample is counted twice.
    auto collect = [&]() {
        while (!pending.empty()) {
            gpu.wait(pending.front().fence);
            const UINT at = pending.front().slot;
            const D3D12_RANGE read{SIZE_T(at) * 16, SIZE_T(at) * 16 + 16};
            void* ticks = nullptr;
            if (SUCCEEDED(readback->Map(0, &read, &ticks))) {
                const auto* pair = static_cast<const uint64_t*>(ticks);
                if (pair[0] && pair[1] > pair[0]) stats.gpuMs.push_back(double(pair[1] - pair[0]) * 1000.0 / double(freq));
                const D3D12_RANGE noWrite{0, 0};
                readback->Unmap(0, &noWrite);
            }
            pending.pop_front();
        }
    };
    const auto start = Clock::now();
    UINT64 submitted = 0;
    for (UINT f = 0; f < o.frames; ++f) {
        if (o.fps > 0) {
            const auto due = start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(f / o.fps));
            std::this_thread::sleep_until(due);
        }
        if (!frame.begin(gpu)) {
            gpu.wait(frame.last);
            if (!frame.begin(gpu)) throw std::runtime_error("frame slot");
        }
        auto* list = frame.list.Get();
        FrameData fd{float(o.width), float(o.height), 1, float(f) / float(o.fps > 0 ? o.fps : 60), 1.0f / float(o.fps > 0 ? o.fps : 60), f, {}};
        Pixel px{};
        std::memset(mapped, 0, blockBytes * 5);
        std::memcpy(static_cast<unsigned char*>(mapped), &fd, 32);
        std::memcpy(static_cast<unsigned char*>(mapped) + blockBytes * 4, &px, 32);
        const UINT slot = UINT(submitted % 8);
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = view;
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->SetGraphicsRootSignature(root.Get());
        if (o.workload == "clear") {
            list->ClearRenderTargetView(rtv, black, 0, nullptr);
        } else if (timed) {
            list->SetPipelineState(pso.Get());
            for (UINT i = 0; i < 5; ++i) list->SetGraphicsRootConstantBufferView(i, upload->GetGPUVirtualAddress() + UINT64(i) * blockBytes);
            D3D12_VIEWPORT vp{0, 0, float(o.width), float(o.height), 0, 1};
            D3D12_RECT rect{0, 0, LONG(o.width), LONG(o.height)};
            list->RSSetViewports(1, &vp);
            list->RSSetScissorRects(1, &rect);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2);
            for (UINT d = 0; d < o.draws; ++d) list->DrawInstanced(3, 1, 0, 0);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2 + 1);
            list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2, 2, readback.Get(), UINT64(slot) * 16);
        }
        const auto cpuStart = Clock::now();
        const auto value = frame.submit(gpu);
        stats.cpuUs.push_back(std::chrono::duration<double, std::micro>(Clock::now() - cpuStart).count());
        ++submitted;
        if (timed) {
            pending.push_back({value, slot});
            if (pending.size() >= 8) collect();
        }
    }
    gpu.wait(gpu.signal());
    collect();
    char adapter[256]{};
    WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, adapter, sizeof(adapter) - 1, nullptr, nullptr);
    printf("{\"api\":\"d3d12\",\"compiler\":\"%s\",\"workload\":\"%s\",\"adapter\":\"%s\",\"width\":%u,\"height\":%u,\"frames\":%u,\"draws\":%u,\"fps\":%.1f,\"timestamp_hz\":%llu,\"vs_bytes\":%zu,\"ps_bytes\":%zu,\"ps_hash\":\"%016llx\",\"cpu_submit_us_mean\":%.3f,\"cpu_submit_us_p50\":%.3f,\"cpu_submit_us_p95\":%.3f,\"gpu_ms_mean\":%.4f,\"gpu_ms_p50\":%.4f,\"gpu_ms_p95\":%.4f,\"gpu_samples\":%zu}\n",
        o.compiler.c_str(), o.workload.c_str(), adapter, o.width, o.height, o.frames, o.draws, o.fps, (unsigned long long)freq, vs.bytes.size(), ps.bytes.size(), (unsigned long long)ps.hash, Stats::mean(stats.cpuUs), Stats::median(stats.cpuUs), Stats::p95(stats.cpuUs), Stats::mean(stats.gpuMs), Stats::median(stats.gpuMs), Stats::p95(stats.gpuMs), stats.gpuMs.size());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        Options o;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            auto value = [&] { if (i + 1 >= argc) throw std::runtime_error("Missing value for " + a); return std::string(argv[++i]); };
            if (a == "--api")
                o.api = value();
            else if (a == "--compiler")
                o.compiler = value();
            else if (a == "--workload")
                o.workload = value();
            else if (a == "--shader")
                o.shader = value();
            else if (a == "--width")
                o.width = UINT(std::stoul(value()));
            else if (a == "--height")
                o.height = UINT(std::stoul(value()));
            else if (a == "--frames")
                o.frames = UINT(std::stoul(value()));
            else if (a == "--draws")
                o.draws = UINT(std::stoul(value()));
            else if (a == "--fps")
                o.fps = std::stod(value());
            else if (a == "--unpaced")
                o.fps = 0;
            else if (a == "--debug")
                o.debug = true;
            else
                throw std::runtime_error("Unknown argument: " + a);
        }
        if (o.api != "d3d11" && o.api != "d3d12") throw std::runtime_error("--api must be d3d11 or d3d12");
        if (o.compiler != "fxc" && o.compiler != "dxc") throw std::runtime_error("--compiler must be fxc or dxc");
        if (o.api == "d3d11" && o.compiler == "dxc") throw std::runtime_error("D3D11 requires FXC DXBC");
        const auto src = source(o);
        // A pipeline state cannot mix a DXBC vertex shader with a DXIL pixel shader, so the
        // vertex shader is compiled with the same compiler as the pixel shader.
        const auto vs = o.compiler == "dxc" ? compileDxc(swnative::vertexSource, "vs_6_0") : compileFxc(swnative::vertexSource, "vs_5_0");
        const auto ps = o.compiler == "dxc" ? compileDxc(src) : compileFxc(src);
        return o.api == "d3d11" ? runD3D11(o, vs, ps) : runD3D12(o, vs, ps);
    } catch (const std::exception& e) {
        std::cerr << "gpu_microbench: " << e.what() << '\n';
        return 1;
    }
}

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3dcompiler.h>
#include "d3d12_dxil.h"
#include "d3d12_surface.h"
#include "native_shader.h"
#include "shader_container.h"
#include <array>
#include <climits>
#include <cstddef>
#include <vector>
#include <cstring>
#include <fstream>
#include <iterator>
#include <iostream>
#include <string>
#include <cmath>

using namespace sw12;
// Half decode for readback. The byte pattern is not the value: a zero channel comes back as
// -0.0 on some vendors, and -0.0 has to compare equal to 0.0 for the probe to mean anything.
static float halfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16;
    const uint32_t exponent = (h >> 10) & 0x1fu, mantissa = h & 0x3ffu;
    float out = exponent ? std::ldexp(1.0f + mantissa / 1024.0f, int(exponent) - 15) : std::ldexp(float(mantissa), -24);
    uint32_t bits = 0;
    std::memcpy(&bits, &out, 4);
    bits |= sign;
    std::memcpy(&out, &bits, 4);
    return out;
}
// Attribution matters: this machine has both an RTX 3090 Ti and an AMD integrated adapter.
static void describe(Device& gpu) {
    DXGI_ADAPTER_DESC1 desc{};
    require(gpu.adapter->GetDesc1(&desc), "probe adapter description");
    char name[256]{};
    WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
    if (FAILED(gpu.device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model)))) model.HighestShaderModel = D3D_SHADER_MODEL_5_1;
    std::cout << "probe adapter LUID " << std::hex << desc.AdapterLuid.HighPart << ":" << desc.AdapterLuid.LowPart << std::dec << " vram " << (desc.DedicatedVideoMemory >> 20) << " MiB, highest shader model 0x" << std::hex << unsigned(model.HighestShaderModel) << std::dec << ": " << name << '\n';
}
// A requested debug layer must fail loudly when Graphics Tools is missing, never pass.
static void enableDebugLayer(bool debug, bool gpuValidation) {
    if (!debug && !gpuValidation) return;
    ComPtr<ID3D12Debug> layer;
    const auto hr = D3D12GetDebugInterface(IID_PPV_ARGS(&layer));
    if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING) throw std::runtime_error("D3D12 debug layer unavailable: install the Windows 'Graphics Tools' optional feature (DISM /Online /Add-Capability /CapabilityName:Tools.Graphics.DirectX~~~~0.0.1.0)");
    require(hr, "D3D12 debug layer");
    layer->EnableDebugLayer();
    if (gpuValidation) {
        // GPU-based validation is a pre-creation device setting on the layer, not a Device option.
        ComPtr<ID3D12Debug3> modern;
        require(layer.As(&modern), "D3D12 debug layer v3 for GPU-based validation");
        modern->SetEnableGPUBasedValidation(TRUE);
        std::cout << "probe GPU-based validation requested\n";
    }
}
static std::string compile(const std::string& src, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "main", profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    require(hr, "probe FXC compile");
    return {static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()};
}
static std::string read(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read probe bytecode");
    std::string b{std::istreambuf_iterator<char>(f), {}};
    const auto kind = swshader::container(b);
    if (kind == swshader::Container::Invalid) throw std::runtime_error("Invalid probe bytecode container");
    std::cout << "probe bytecode container " << (kind == swshader::Container::Dxil ? "DXIL" : "DXBC") << " (" << b.size() << " bytes)\n";
    return b;
}
static ComPtr<ID3D12RootSignature> root(Device& gpu) {
    D3D12_ROOT_PARAMETER p[2]{};
    for (UINT i = 0; i < 2; ++i) {
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        p[i].Constants.ShaderRegister = i ? 7 : 0;
        p[i].Constants.Num32BitValues = 8;
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 2;
    desc.pParameters = p;
    ComPtr<ID3DBlob> blob, errors;
    require(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors), "probe root serialization");
    ComPtr<ID3D12RootSignature> result;
    require(gpu.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&result)), "probe root signature");
    return result;
}
static ComPtr<ID3D12PipelineState> pipeline(Device& gpu, ID3D12RootSignature* sig, const std::string& vs, const std::string& ps, DXGI_FORMAT fmt) {
    // Same invariant as the renderer: report a legacy DXBC stage instead of
    // letting the driver answer with an opaque E_INVALIDARG.
    require_dxil(vs, "vertex");
    require_dxil(ps, "pixel");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = sig;
    p.VS = {vs.data(), vs.size()};
    p.PS = {ps.data(), ps.size()};
    auto& rt = p.BlendState.RenderTarget[0];
    rt.SrcBlend = rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D12_BLEND_ZERO;
    rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.DepthStencilState.FrontFace = p.DepthStencilState.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = 1;
    p.RTVFormats[0] = fmt;
    p.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> result;
    require(gpu.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&result)), "probe pipeline");
    return result;
}
static ComPtr<ID3D12Resource> resource(Device& gpu, D3D12_RESOURCE_DESC desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> out;
    require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&out)), "probe resource");
    return out;
}
static ComPtr<ID3D12Resource> readback(Device& gpu, UINT64 size) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return resource(gpu, d, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
}
static void draw(ID3D12GraphicsCommandList* list, ID3D12RootSignature* sig, ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE view, UINT w, UINT h, UINT encoding) {
    struct FrameData {
        float w, h, z, t, dt;
        uint32_t frame;
        float pad[2];
    } data{float(w), float(h), 1, 0, 0, 0, {}};
    static_assert(sizeof(data) == 32);
    swcolor::DisplayInfo display{};
    display.whiteNits = 160;
    display.peakNits = 1000;
    display.headroom = 6.25f;
    display.encoding = static_cast<swcolor::SurfaceEncoding>(encoding);
    static_assert(sizeof(display) == 32);
    list->SetGraphicsRootSignature(sig);
    list->SetPipelineState(pso);
    list->SetGraphicsRoot32BitConstants(0, 8, &data, 0);
    list->SetGraphicsRoot32BitConstants(1, 8, &display, 0);
    D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    D3D12_RECT rect{0, 0, LONG(w), LONG(h)};
    list->RSSetViewports(1, &vp);
    list->RSSetScissorRects(1, &rect);
    list->OMSetRenderTargets(1, &view, FALSE, nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}
static void offscreen(Device& gpu, ID3D12RootSignature* sig, const std::string& vs, const std::string& ps, DXGI_FORMAT fmt, UINT encoding) {
    constexpr UINT w = 16, h = 8;
    auto pso = pipeline(gpu, sig, vs, ps, fmt);
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    auto target = resource(gpu, d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> rtv;
    require(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv)), "probe RTV heap");
    auto view = rtv->GetCPUDescriptorHandleForHeapStart();
    gpu.device->CreateRenderTargetView(target.Get(), nullptr, view);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 size = 0;
    gpu.device->GetCopyableFootprints(&d, 0, 1, 0, &footprint, nullptr, nullptr, &size);
    auto pixels = readback(gpu, size);
    auto ticks = readback(gpu, 16);
    D3D12_QUERY_HEAP_DESC q{};
    q.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    q.Count = 2;
    ComPtr<ID3D12QueryHeap> query;
    require(gpu.device->CreateQueryHeap(&q, IID_PPV_ARGS(&query)), "probe query heap");
    Frame frame(gpu);
    if (!frame.begin(gpu)) throw std::runtime_error("New frame busy");
    auto* list = frame.list.Get();
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    draw(list, sig, pso.Get(), view, w, h, encoding);
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list->ResolveQueryData(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, ticks.Get(), 0);
    transition(list, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = target.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource = pixels.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = footprint;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.wait(frame.submit(gpu));
    const D3D12_RANGE noWrite{0, 0}, pixelRange{0, SIZE_T(size)}, tickRange{0, 16};
    void* mapped = nullptr;
    require(pixels->Map(0, &pixelRange, &mapped), "probe pixel map");
    // The wrapper writes unit authored magenta through the encoding transform, so the expected
    // value is (scale,0,scale,1) with scale = whiteNits/80 at 160 nits for absolute scRGB.
    const float scale = encoding == 2 ? 160.0f / 80.0f : 1.0f;
    bool valid = true;
    for (UINT y = 0; y < h && valid; ++y)
        for (UINT x = 0; x < w && valid; ++x) {
            const auto* row = static_cast<const unsigned char*>(mapped) + footprint.Offset + y * footprint.Footprint.RowPitch;
            if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
                const unsigned char expected[]{255, 0, 255, 255};
                if (std::memcmp(row + x * 4, expected, 4) == 0) continue;
                const auto* p = row + x * 4;
                std::cerr << "probe pixel mismatch at " << x << ',' << y << ": got " << unsigned(p[0]) << ',' << unsigned(p[1]) << ',' << unsigned(p[2]) << ',' << unsigned(p[3]) << " want 255,0,255,255\n";
                valid = false;
            } else {
                const auto* half = reinterpret_cast<const uint16_t*>(row + x * 8);
                const float want[]{scale, 0.0f, scale, 1.0f};
                float got[4]{};
                for (unsigned c = 0; c < 4; ++c) {
                    got[c] = halfToFloat(half[c]);
                    if (std::fabs(got[c] - want[c]) > 1e-6f) valid = false;
                }
                if (valid) continue;
                std::cerr << "probe pixel mismatch at " << x << ',' << y << ": got " << got[0] << ',' << got[1] << ',' << got[2] << ',' << got[3] << " want " << want[0] << ',' << want[1] << ',' << want[2] << ',' << want[3] << '\n';
            }
        }
    pixels->Unmap(0, &noWrite);
    if (!valid) throw std::runtime_error("Probe image mismatch");
    require(ticks->Map(0, &tickRange, &mapped), "probe timestamp map");
    uint64_t values[2]{};
    std::memcpy(values, mapped, sizeof(values));
    ticks->Unmap(0, &noWrite);
    UINT64 freq = 0;
    require(gpu.queue->GetTimestampFrequency(&freq), "probe timestamp frequency");
    if (!freq || values[1] < values[0]) throw std::runtime_error("Invalid probe timestamp");
    UINT64 cpuTicks = 0, gpuTicks = 0;
    const bool calibrated = SUCCEEDED(gpu.queue->GetClockCalibration(&gpuTicks, &cpuTicks));
    std::cout << "PASS: offscreen format " << unsigned(fmt) << " encoding " << encoding << ", timestamp delta " << values[1] - values[0] << " ticks at " << freq << " Hz (" << 1e9 / double(freq) << " ns/tick), clock calibration " << (calibrated ? "available" : "unavailable") << " (not a benchmark)\n";
}
// Every stored message is reported with its severity. Only error and corruption severity fail
// the probe, but a suppressed warning would hide the same defect one severity lower.
static void drainMessages(Device& gpu, const char* stage) {
    ComPtr<ID3D12InfoQueue> info;
    require(gpu.device.As(&info), "probe debug info queue");
    const UINT64 count = info->GetNumStoredMessages();
    unsigned errors = 0;
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        require(info->GetMessage(i, nullptr, &bytes), "probe debug message size");
        std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        require(info->GetMessage(i, m, &bytes), "probe debug message");
        const char* severity = m->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ? "CORRUPTION" : m->Severity == D3D12_MESSAGE_SEVERITY_ERROR ? "ERROR"
            : m->Severity == D3D12_MESSAGE_SEVERITY_WARNING                                                                                  ? "WARNING"
            : m->Severity == D3D12_MESSAGE_SEVERITY_INFO                                                                                     ? "INFO"
                                                                                                                                             : "MESSAGE";
        std::cout << "debug[" << stage << "] " << severity << " id " << m->ID << ": " << m->pDescription << '\n';
        if (m->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || m->Severity == D3D12_MESSAGE_SEVERITY_ERROR)
            ++errors;
        else if (m->Severity == D3D12_MESSAGE_SEVERITY_WARNING || m->Severity == D3D12_MESSAGE_SEVERITY_INFO)
            std::cerr << "debug[" << stage << "] non-fatal " << severity << ": " << m->pDescription << '\n';
    }
    info->ClearStoredMessages();
    if (errors) throw std::runtime_error("D3D12 debug layer reported error or corruption severity");
    std::cout << "PASS: debug layer reported " << count << " stored messages at " << stage << ", none at error or corruption severity\n";
}
static void probeComposition(Device& gpu) {
    for (auto fmt : {Surface::Format::SDR8, Surface::Format::SDR10, Surface::Format::LinearSDR16, Surface::Format::ScRGB16, Surface::Format::PQ10}) {
        Surface s(gpu, 64, 64, fmt);
        DXGI_SWAP_CHAIN_DESC1 d{};
        require(s.swap->GetDesc1(&d), "probe swapchain description");
        UINT srgb = 0, linear = 0, pq = 0, latency = 0;
        require(s.swap->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &srgb), "probe sRGB colour space");
        require(s.swap->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, &linear), "probe linear colour space");
        require(s.swap->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &pq), "probe PQ colour space");
        require(s.swap->GetMaximumFrameLatency(&latency), "probe frame latency");
        const UINT index = s.index();
        if (index >= Surface::count || !s.buffers[index]) throw std::runtime_error("D3D12 composition back buffer missing");
        D3D12_RESOURCE_DESC buffer{};
        buffer = s.buffers[index]->GetDesc();
        if (buffer.Format != d.Format) throw std::runtime_error("D3D12 composition back buffer format mismatch");
        std::cout << "PASS: composition requested " << unsigned(fmt) << " actual " << unsigned(s.actual) << " dxgi " << unsigned(d.Format) << " buffers " << d.BufferCount << " alpha " << unsigned(d.AlphaMode) << " effect " << unsigned(d.SwapEffect) << " latency " << latency << " backbuffer " << index << " srgb-support " << srgb << " linear-support " << linear << " pq-support " << pq << " (no presentation)\n";
    }
}
int main(int argc, char** argv) {
    try {
        bool warp = true, debug = false, composition = false, gpuValidation = false;
        const char *vsPath = nullptr, *psPath = nullptr, *emit = nullptr;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--hardware")
                warp = false;
            else if (a == "--debug")
                debug = true;
            else if (a == "--gpu-validation")
                debug = gpuValidation = true;
            else if (a == "--composition")
                composition = true;
            else if (a == "--vs" && i + 1 < argc)
                vsPath = argv[++i];
            else if (a == "--ps" && i + 1 < argc)
                psPath = argv[++i];
            else if (a == "--emit-source" && i + 1 < argc)
                emit = argv[++i];
            else
                throw std::runtime_error("Unknown or incomplete probe option");
        }
        const auto wrapped = swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(1,0,1,1);}");
        if (emit) {
            std::ofstream vs(std::string(emit) + ".vs.hlsl", std::ios::binary), ps(std::string(emit) + ".ps.hlsl", std::ios::binary);
            vs << swnative::vertexSource;
            ps << wrapped;
            if (!vs || !ps) throw std::runtime_error("Probe source write failed");
            return 0;
        }
        if (composition && warp) throw std::runtime_error("Composition probe requires --hardware");
        if (!!vsPath != !!psPath) throw std::runtime_error("Provide both --vs and --ps");
        const auto vs = vsPath ? read(vsPath) : sw12::compile_stage(swnative::vertexSource, "vs");
        const auto ps = psPath ? read(psPath) : sw12::compile_stage(wrapped, "ps");
        enableDebugLayer(debug, gpuValidation);
        Device gpu(nullptr, warp, debug);
        describe(gpu);
        auto sig = root(gpu);
        offscreen(gpu, sig.Get(), vs, ps, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
        offscreen(gpu, sig.Get(), vs, ps, DXGI_FORMAT_R16G16B16A16_FLOAT, 1);
        offscreen(gpu, sig.Get(), vs, ps, DXGI_FORMAT_R16G16B16A16_FLOAT, 2);
        if (composition) probeComposition(gpu);
        if (debug) drainMessages(gpu, "before device release");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "D3D12 probe: " << e.what() << '\n';
        return 1;
    }
}

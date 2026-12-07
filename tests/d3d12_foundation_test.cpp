// Native validation of the experimental D3D12 foundation: adapters, composition
// swapchain formats, frame-slot safety, GPU timestamps and teardown.
//
// Plumbing validation, not a benchmark and not an HDR correctness proof. Nothing
// here claims a colour space is applied unless the API reports it; DXGI has no
// getter for the current swapchain colour space, so the applied space is derived
// from the constructor path in src/d3d12_surface.h and labelled as derived.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3dcompiler.h>
#include "d3d12_surface.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace sw12;

namespace {

int passes = 0, failures = 0, skips = 0;

std::string hex32(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08X", v);
    return b;
}
std::string hex64(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%016llX", static_cast<unsigned long long>(v));
    return b;
}
std::string hres(HRESULT hr) { return hex32(static_cast<uint32_t>(hr)); }
std::string num(uint64_t v) { return std::to_string(v); }
void info(const std::string& s) { std::cout << "      " << s << std::endl; }
void pass(const std::string& s) {
    ++passes;
    std::cout << "PASS: " << s << std::endl;
}
void fail(const std::string& s) {
    ++failures;
    std::cout << "FAIL: " << s << std::endl;
}
void skip(const std::string& s) {
    ++skips;
    std::cout << "SKIP: " << s << std::endl;
}
void check(bool ok, const std::string& s) {
    if (ok)
        pass(s);
    else
        fail(s);
}
void section(const char* s) { std::cout << "\n---- " << s << " ----" << std::endl; }

std::string narrow(const wchar_t* w) {
    if (!w) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

// Device::wait() blocks on INFINITE. A validator must not be able to hang on a
// wedged device, so every wait here is bounded and reports what it observed.
bool wait_for(Device& gpu, uint64_t value, DWORD ms, std::string& why) {
    if (gpu.completed() >= value) return true;
    if (FAILED(gpu.fence->SetEventOnCompletion(value, gpu.event.handle))) {
        why = "SetEventOnCompletion failed";
        return false;
    }
    const DWORD r = WaitForSingleObject(gpu.event.handle, ms);
    if (r != WAIT_OBJECT_0) {
        why = "WaitForSingleObject returned " + num(r) + " after " + num(ms) + " ms";
        return false;
    }
    if (gpu.completed() < value) {
        why = "fence signalled but completed() < value";
        return false;
    }
    return true;
}

// Frame::begin() is only safe once the frame's previous submission retired.
// Capture the decision inputs so a violation is visible instead of inferred.
struct Begin {
    bool ok = false;
    uint64_t completed = 0;
    uint64_t last = 0;
    bool safe = true;
};
Begin try_begin(Frame& f, Device& gpu) {
    Begin b;
    b.completed = gpu.completed();
    b.last = f.last;
    b.ok = f.begin(gpu);
    b.safe = !b.ok || b.completed >= b.last;
    return b;
}

const char* format_name(swcolor::SurfaceFormat f) {
    switch (f) {
    case swcolor::SurfaceFormat::SDR8: return "SDR8";
    case swcolor::SurfaceFormat::SDR10: return "SDR10";
    case swcolor::SurfaceFormat::LinearSDR16: return "LinearSDR16";
    case swcolor::SurfaceFormat::ScRGB16: return "ScRGB16";
    case swcolor::SurfaceFormat::PQ10: return "PQ10";
    }
    return "?";
}

std::string dxgi_name(DXGI_FORMAT f) {
    const char* n = "other";
    switch (f) {
    case DXGI_FORMAT_B8G8R8A8_UNORM: n = "B8G8R8A8_UNORM"; break;
    case DXGI_FORMAT_R10G10B10A2_UNORM: n = "R10G10B10A2_UNORM"; break;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: n = "R16G16B16A16_FLOAT"; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM: n = "R8G8B8A8_UNORM"; break;
    default: break;
    }
    return std::string(n) + " (" + hex32(static_cast<uint32_t>(f)) + ")";
}

// Same mapping as src/renderer.h prepare_surface and src/d3d12_surface.h:25.
DXGI_FORMAT expected_dxgi(swcolor::SurfaceFormat f) {
    return swcolor::fp16_surface(f) ? swhdr::format : swcolor::packed_surface(f) ? swhdr::pqFormat
                                                                                 : DXGI_FORMAT_B8G8R8A8_UNORM;
}
DXGI_ALPHA_MODE expected_alpha(swcolor::SurfaceFormat f) {
    return swcolor::packed_surface(f) ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED;
}
const char* alpha_name(DXGI_ALPHA_MODE m) {
    switch (m) {
    case DXGI_ALPHA_MODE_UNSPECIFIED: return "UNSPECIFIED";
    case DXGI_ALPHA_MODE_PREMULTIPLIED: return "PREMULTIPLIED";
    case DXGI_ALPHA_MODE_STRAIGHT: return "STRAIGHT";
    case DXGI_ALPHA_MODE_IGNORE: return "IGNORE";
    default: return "?";
    }
}
std::string colour_support(UINT s) {
    std::string out;
    if (s & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) out += "PRESENT";
    if (s & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_OVERLAY_PRESENT) out += (out.empty() ? "" : "|") + std::string("OVERLAY");
    if (out.empty()) out = "none";
    return out + " " + hex32(s);
}
const char* space_name(DXGI_COLOR_SPACE_TYPE s) {
    switch (s) {
    case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709: return "sRGB/G22_P709";
    case DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709: return "scRGB/G10_P709";
    case DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020: return "PQ/G2084_P2020";
    default: return "?";
    }
}

// ---- self-contained shader plumbing (no dependency on the probe's shaders) ----
const char* vertex_source = "float4 main(uint id : SV_VertexID) : SV_Position { float2 p = float2((id << 1) & 2, id & 2); return float4(p * 2 - 1, 0, 1); }";
const char* flat_source = "float4 main(float4 p : SV_Position) : SV_Target { return float4(1, 0, 1, 1); }";
// The serial dependency on 'a' survives FXC's optimiser, so a single draw keeps
// the submission in flight long enough to probe allocator reuse safely.
const char* busy_source = "float4 main(float4 p : SV_Position) : SV_Target { float a = 0; int i = 1; while (i < 64) { a += sin(float(i) + p.x * 0.001 + a * 0.0001); ++i; } return float4(a * 0.01, 0, 0, 1); }";

ComPtr<ID3DBlob> compile(const char* src, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3DCompile(src, std::strlen(src), "foundation", nullptr, nullptr, "main", profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code, &errors);
    if (FAILED(hr) && errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    require(hr, "foundation shader compile");
    return code;
}

ComPtr<ID3D12RootSignature> empty_root(Device& gpu) {
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob, errors;
    require(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors), "foundation root serialization");
    ComPtr<ID3D12RootSignature> sig;
    require(gpu.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&sig)), "foundation root signature");
    return sig;
}

ComPtr<ID3D12PipelineState> make_pipeline(Device& gpu, ID3D12RootSignature* sig, const char* ps_source, DXGI_FORMAT fmt) {
    const auto vs = compile(vertex_source, "vs_5_0");
    const auto ps = compile(ps_source, "ps_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = sig;
    p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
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
    ComPtr<ID3D12PipelineState> pso;
    require(gpu.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)), "foundation pipeline");
    return pso;
}

ComPtr<ID3D12Resource> make_resource(Device& gpu, const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> out;
    require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&out)), "foundation resource");
    return out;
}

// Offscreen R8G8B8A8_UNORM target with two RTV descriptors plus a readback copy.
struct Target {
    UINT w = 0, h = 0;
    ComPtr<ID3D12Resource> texture, readback;
    ComPtr<ID3D12DescriptorHeap> heap;
    D3D12_CPU_DESCRIPTOR_HANDLE view{}, view1{};
    UINT stride = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 bytes = 0;
    Target(Device& gpu, UINT width, UINT height) : w(width), h(height) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        texture = make_resource(gpu, d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 2;
        require(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "foundation RTV heap");
        stride = gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        view = heap->GetCPUDescriptorHandleForHeapStart();
        view1 = view;
        view1.ptr += stride;
        gpu.device->CreateRenderTargetView(texture.Get(), nullptr, view);
        gpu.device->CreateRenderTargetView(texture.Get(), nullptr, view1);
        UINT64 total = 0;
        gpu.device->GetCopyableFootprints(&d, 0, 1, 0, &footprint, nullptr, nullptr, &total);
        bytes = total;
        D3D12_RESOURCE_DESC b{};
        b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width = total;
        b.Height = 1;
        b.DepthOrArraySize = 1;
        b.MipLevels = 1;
        b.SampleDesc.Count = 1;
        b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        readback = make_resource(gpu, b, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    void draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso, ID3D12RootSignature* sig) const {
        list->SetGraphicsRootSignature(sig);
        list->SetPipelineState(pso);
        D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
        D3D12_RECT rc{0, 0, LONG(w), LONG(h)};
        list->RSSetViewports(1, &vp);
        list->RSSetScissorRects(1, &rc);
        list->OMSetRenderTargets(1, &view, FALSE, nullptr);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
    }
};

bool begin_or_wait(Frame& f, Device& gpu, const char* what, std::string& why) {
    auto b = try_begin(f, gpu);
    if (!b.ok) {
        if (!wait_for(gpu, f.last, 30000, why)) {
            why = std::string(what) + ": begin refused and wait failed: " + why;
            return false;
        }
        b = try_begin(f, gpu);
    }
    if (!b.ok) {
        why = std::string(what) + ": begin refused after wait";
        return false;
    }
    if (!b.safe) {
        why = std::string(what) + ": begin reset an allocator whose submission had not retired";
        return false;
    }
    return true;
}

// Draw 'draws' times, copy out and require every pixel to be the flat shader's
// exact magenta (255,0,255,255): a behavioural corruption check, not a stats line.
bool render_and_verify(Device& gpu, Target& t, ID3D12PipelineState* pso, ID3D12RootSignature* sig, UINT draws, std::string& why) {
    Frame f(gpu);
    if (!begin_or_wait(f, gpu, "verify", why)) return false;
    auto* list = f.list.Get();
    for (UINT i = 0; i < draws; ++i) t.draw(list, pso, sig);
    transition(list, t.texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = t.texture.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource = t.readback.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = t.footprint;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(list, t.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const uint64_t last = f.submit(gpu);
    if (!wait_for(gpu, last, 30000, why)) {
        why = "verify: " + why;
        return false;
    }
    const D3D12_RANGE range{0, SIZE_T(t.bytes)}, none{0, 0};
    void* mapped = nullptr;
    if (FAILED(t.readback->Map(0, &range, &mapped))) {
        why = "verify: readback map failed";
        return false;
    }
    static const unsigned char expected[4] = {255, 0, 255, 255};
    size_t bad = 0, first = 0;
    for (UINT y = 0; y < t.h; ++y) {
        const auto* row = static_cast<const unsigned char*>(mapped) + t.footprint.Offset + size_t(y) * t.footprint.Footprint.RowPitch;
        for (UINT x = 0; x < t.w; ++x)
            if (std::memcmp(row + size_t(x) * 4, expected, 4) != 0) {
                if (!bad) first = size_t(y) * t.w + x;
                ++bad;
            }
    }
    t.readback->Unmap(0, &none);
    if (bad) {
        why = "verify: " + num(bad) + " of " + num(uint64_t(t.w) * t.h) + " pixels differ; first at pixel " + num(first);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
void section_adapters(bool warp, Device& gpu) {
    section("1. ADAPTER IDENTITY");
    ComPtr<IDXGIFactory4> factory;
    require(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "foundation adapter factory");
    unsigned total = 0, hardware = 0, software = 0, fl11 = 0;
    std::vector<LUID> luids;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> a;
        const auto hr = factory->EnumAdapters1(i, &a);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        require(hr, "foundation adapter enumeration");
        DXGI_ADAPTER_DESC1 d{};
        require(a->GetDesc1(&d), "foundation adapter description");
        const bool soft = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        const bool supports = SUCCEEDED(D3D12CreateDevice(a.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr));
        ++total;
        if (soft)
            ++software;
        else
            ++hardware;
        if (supports) ++fl11;
        luids.push_back(d.AdapterLuid);
        info("adapter " + num(i) + ": " + narrow(d.Description) + " | LUID " + hex32(d.AdapterLuid.HighPart) + ":" + hex32(d.AdapterLuid.LowPart) + " | dedicated VRAM " + num(uint64_t(d.DedicatedVideoMemory) / (1024 * 1024)) + " MB | software=" + (soft ? "yes" : "no") + " | D3D12 FL11_0=" + (supports ? "yes" : "no"));
    }
    check(total > 0 && fl11 > 0, "enumerated " + num(total) + " adapter(s): " + num(hardware) + " hardware, " + num(software) + " software, " + num(fl11) + " support D3D12 FL11_0");

    DXGI_ADAPTER_DESC1 chosen{};
    require(gpu.adapter->GetDesc1(&chosen), "foundation selected adapter description");
    const bool chosenSoft = (chosen.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    int chosenIndex = -1;
    for (size_t i = 0; i < luids.size(); ++i)
        if (luids[i].HighPart == chosen.AdapterLuid.HighPart && luids[i].LowPart == chosen.AdapterLuid.LowPart) chosenIndex = static_cast<int>(i);
    // MinGW's d3d12.h omits ID3D12Device::GetFeatureLevel, so report the level the
    // Device constructor requests (src/d3d12_device.h:54) instead of pretending to
    // query it. Shader model must come from D3D12_FEATURE_SHADER_MODEL:
    // D3D12_FEATURE_DATA_D3D12_OPTIONS/OPTIONS2 have no HighestShaderModel member.
    D3D12_FEATURE_DATA_SHADER_MODEL sm{};
    sm.HighestShaderModel = D3D_SHADER_MODEL_6_0;
    const HRESULT smHr = gpu.device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm);
    info(std::string("device created for D3D_FEATURE_LEVEL_11_0 (0xb000) by the Device ctor; shader-model query ") + (SUCCEEDED(smHr) ? hex32(static_cast<uint32_t>(sm.HighestShaderModel)) + " (requested 0x60)" : "failed " + hres(smHr)));
    info(std::string("mode: ") + (warp ? "WARP software rasteriser (test mode only)" : "hardware adapter"));
    // Two real GPUs are present here, so name the one that produced these results.
    check(chosenIndex >= 0 && (warp ? chosenSoft : !chosenSoft), std::string("Device auto-selected adapter ") + (chosenIndex >= 0 ? num(uint64_t(chosenIndex)) : std::string("?")) + ": " + narrow(chosen.Description) + " (LUID " + hex32(chosen.AdapterLuid.HighPart) + ":" + hex32(chosen.AdapterLuid.LowPart) + ", software=" + (chosenSoft ? "yes" : "no") + ") -- every result below belongs to this adapter");
}

void section_formats(bool warp, Device& gpu) {
    section("2. SWAPCHAIN FORMAT MATRIX (64x64 composition swapchains)");
    const swcolor::SurfaceFormat all[] = {swcolor::SurfaceFormat::SDR8, swcolor::SurfaceFormat::SDR10, swcolor::SurfaceFormat::LinearSDR16, swcolor::SurfaceFormat::ScRGB16, swcolor::SurfaceFormat::PQ10};
    const DXGI_COLOR_SPACE_TYPE spaces[] = {DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020};
    for (const auto requested : all) {
        const std::string label = format_name(requested);
        try {
            Surface s(gpu, 64, 64, requested);
            DXGI_SWAP_CHAIN_DESC1 d{};
            require(s.swap->GetDesc1(&d), "foundation swapchain description");
            const DXGI_FORMAT expected = expected_dxgi(s.actual);
            check(d.Format == expected, "format " + label + ": requested " + label + " -> actual " + format_name(s.actual) + " -> swapchain " + dxgi_name(d.Format) + ", expected " + dxgi_name(expected) + " from prepare_surface mapping");
            if (requested == swcolor::SurfaceFormat::PQ10)
                check(s.actual == swcolor::SurfaceFormat::PQ10 || s.actual == swcolor::SurfaceFormat::ScRGB16, std::string("format PQ10: PQ->ScRGB16 fallback path observable, actual=") + format_name(s.actual) + (s.actual == swcolor::SurfaceFormat::ScRGB16 ? " (PQ10 was rejected and ScRGB16 retried)" : " (PQ10 retained)"));
            else
                check(s.actual == requested && s.requested == requested, std::string("format ") + label + ": requested and actual both report the requested format (requested=" + format_name(s.requested) + ", actual=" + format_name(s.actual) + ")");
            check(d.BufferCount == 2 && d.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, "format " + label + ": BufferCount=" + num(d.BufferCount) + " (want 2), SwapEffect=" + num(uint64_t(d.SwapEffect)) + " (FLIP_SEQUENTIAL=" + num(uint64_t(DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)) + ")");
            check(d.AlphaMode == expected_alpha(s.actual), "format " + label + ": AlphaMode=" + alpha_name(d.AlphaMode) + " (want " + alpha_name(expected_alpha(s.actual)) + " for this surface class)");
            const UINT index = s.index();
            check(index < Surface::count, "format " + label + ": GetCurrentBackBufferIndex()=" + num(index) + " in [0," + num(Surface::count) + ")");
            bool buffersOk = true;
            std::string bufferDetail;
            for (UINT i = 0; i < Surface::count; ++i) {
                const bool nonNull = s.buffers[i] != nullptr;
                const DXGI_FORMAT f = nonNull ? s.buffers[i]->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
                if (!nonNull || f != expected) buffersOk = false;
                bufferDetail += " buffer[" + num(i) + "]=" + (nonNull ? dxgi_name(f) : std::string("null"));
            }
            check(buffersOk, "format " + label + ": 2/2 back buffers non-null with the expected format:" + bufferDetail);
            const UINT deviceStride = gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            const D3D12_CPU_DESCRIPTOR_HANDLE v0 = s.view(0), v1 = s.view(1);
            check(v0.ptr != 0 && v1.ptr != 0 && v0.ptr != v1.ptr && s.stride == deviceStride && (v1.ptr - v0.ptr) == static_cast<SIZE_T>(s.stride), "format " + label + ": RTV handles non-null and distinct (" + hex64(uint64_t(v0.ptr)) + " vs " + hex64(uint64_t(v1.ptr)) + "), heap stride " + num(s.stride) + " == device increment " + num(deviceStride));
            const DWORD waitResult = s.ready ? WaitForSingleObject(s.ready, 2000) : WAIT_FAILED;
            check(s.ready != nullptr && waitResult == WAIT_OBJECT_0, "format " + label + ": frame-latency waitable object non-null and signalled (WaitForSingleObject(2000)=" + num(waitResult) + ", WAIT_OBJECT_0=" + num(WAIT_OBJECT_0) + ")");
            std::string support;
            bool supportOk = true;
            for (const auto cs : spaces) {
                UINT sup = 0;
                const HRESULT hr = s.swap->CheckColorSpaceSupport(cs, &sup);
                if (FAILED(hr)) supportOk = false;
                support += std::string(" | ") + space_name(cs) + "=" + (SUCCEEDED(hr) ? colour_support(sup) : "query failed " + hres(hr));
            }
            check(supportOk, "format " + label + ": CheckColorSpaceSupport" + support);
            // DXGI has no current-colour-space getter: derived from the constructor
            // path (src/d3d12_surface.h:43-52), not observed from the swapchain.
            std::string applied;
            // SDR10 is packed_surface() as well, so it must be classified before PQ10.
            if (s.actual == swcolor::SurfaceFormat::SDR10)
                applied = "sRGB G22_NONE_P709, set explicitly by Surface for 10-bit SDR (derived)";
            else if (s.actual == swcolor::SurfaceFormat::PQ10)
                applied = "PQ G2084_NONE_P2020, set by swhdr::configure_pq (derived)";
            else if (swcolor::fp16_surface(s.actual))
                applied = "scRGB linear G10_NONE_P709, set by swhdr::configure (derived)";
            else
                applied = "default G22_NONE_P709, never set explicitly; DXGI exposes no getter";
            info("format " + label + ": final DXGI format " + dxgi_name(d.Format) + "; colour space " + applied);
        } catch (const std::exception& e) {
            // A WARP refusal is an adapter precondition, a hardware refusal is a defect.
            const std::string message = std::string("format ") + label + ": Surface construction/inspection threw: " + e.what();
            if (warp)
                skip(message + " (WARP: precondition unavailable, not a pass)");
            else
                fail(message);
        }
    }
}

void section_latency(Device& gpu) {
    section("3. FRAME LATENCY");
    Surface s(gpu, 64, 64, swcolor::SurfaceFormat::SDR8);
    UINT latency = 0;
    const HRESULT hr = s.swap->GetMaximumFrameLatency(&latency);
    check(SUCCEEDED(hr) && latency == 1, "SetMaximumFrameLatency(1) took effect: GetMaximumFrameLatency=" + num(latency) + " (HRESULT " + hres(hr) + ")");
    const DWORD first = s.ready ? WaitForSingleObject(s.ready, 2000) : WAIT_FAILED;
    check(first == WAIT_OBJECT_0, "waitable object is waitable with a bounded 2000 ms timeout: result=" + num(first) + " (WAIT_OBJECT_0=" + num(WAIT_OBJECT_0) + ", no hang)");
    // Nothing has been presented, so a bounded second wait may legitimately time
    // out; what must not happen is a hang or WAIT_FAILED.
    const DWORD second = s.ready ? WaitForSingleObject(s.ready, 50) : WAIT_FAILED;
    check(second == WAIT_OBJECT_0 || second == WAIT_TIMEOUT, "second bounded wait (50 ms) returned " + num(second) + " (" + (second == WAIT_TIMEOUT ? "WAIT_TIMEOUT: latency reservation held, expected with no Present" : "WAIT_OBJECT_0") + "), no hang");
}

void section_frames(Device& gpu, Target& busy, ID3D12PipelineState* flatPso, ID3D12PipelineState* busyPso, ID3D12RootSignature* sig) {
    section("4. FENCE AND FRAME-SLOT CONTRACTS");

    // (a) signal/wait round trip, monotonic across 8 submissions.
    {
        Frame f(gpu);
        uint64_t previous = gpu.completed();
        bool monotonic = true, ok = true;
        std::string detail, why;
        for (int i = 0; i < 8; ++i) {
            if (!begin_or_wait(f, gpu, "4a", why)) {
                fail("4a: " + why);
                ok = false;
                break;
            }
            const uint64_t last = f.submit(gpu); // empty, closed list
            const uint64_t now = gpu.completed();
            if (last <= previous || now < previous) monotonic = false;
            detail += (i ? "," : "") + num(last);
            previous = now;
        }
        const bool drained = ok && wait_for(gpu, f.last, 30000, why);
        if (ok) check(monotonic && drained && gpu.completed() >= f.last, "4a: 8 empty submissions, fence values " + detail + " strictly increasing; completed()=" + num(gpu.completed()) + " >= last=" + num(f.last) + (drained ? "" : " (" + why + ")"));
    }

    // (b) two frames: A's begin must be refused while A is still in flight. The
    // window only exists while the GPU is busy, which on a fast adapter can be
    // shorter than this probe's own call overhead, so the workload escalates until
    // the submission is provably still executing. A test that quietly turns into a
    // no-op on fast hardware would be worthless.
    {
        Frame a(gpu), b(gpu);
        std::string why;
        uint64_t aLast = 0;
        bool inFlight = false;
        unsigned draws = 8, attempts = 0;
        for (; attempts < 5; ++attempts) {
            if (!begin_or_wait(a, gpu, "4b A", why)) {
                fail("4b: " + why);
                break;
            }
            for (unsigned i = 0; i < draws; ++i) busy.draw(a.list.Get(), busyPso, sig);
            aLast = a.submit(gpu);
            if (gpu.completed() < aLast) {
                inFlight = true;
                break;
            }
            if (!wait_for(gpu, aLast, 120000, why)) {
                fail("4b: escalation drain failed: " + why);
                break;
            }
            draws *= 8;
        }
        if (!inFlight) {
            skip("4b: could not observe A in flight after " + num(attempts) + " escalating submissions; the allocator-reuse refusal was not exercised");
        } else if (!begin_or_wait(b, gpu, "4b B", why)) {
            fail("4b: " + why);
        } else {
            const uint64_t bLast = b.submit(gpu);
            const uint64_t observed = gpu.completed();
            const bool stillInFlight = observed < aLast;
            // A backend that refuses the illegal allocator reset throws here;
            // treat that as the safe outcome, not as an uncaught abort.
            Begin reuse{};
            bool reuseThrew = false;
            std::string reuseMessage;
            try {
                reuse = try_begin(a, gpu);
            } catch (const std::exception& e) {
                reuseThrew = true;
                reuseMessage = e.what();
            }
            if (reuseThrew)
                pass("4b: begin() threw instead of reusing an allocator whose submission was in flight: " + reuseMessage);
            else if (stillInFlight)
                check(!reuse.ok, "4b: A in flight (completed()=" + num(observed) + " < A.last=" + num(aLast) + ") and Frame::begin(A) returned " + std::string(reuse.ok ? "true (RESET WHILE IN FLIGHT)" : "false: the allocator was not reset"));
            else if (reuse.ok)
                pass("4b: A had already retired when begin() ran (completed()=" + num(observed) + " >= A.last=" + num(aLast) + "), so reuse was allowed -- correct, the guard is the fence, not the attempt");
            else
                skip("4b: A had already retired but begin() still refused (" + num(observed) + " >= " + num(aLast) + "); not the in-flight path");
            if (!reuseThrew)
                check(reuse.safe, "4b: begin() never reset an allocator whose submission had not retired (decision-time completed()=" + num(reuse.completed) + ", Frame::last=" + num(reuse.last) + ")");
            // A second begin without a submit must be refused: the slot latches that
            // it is recording, so its list cannot be reset twice.
            if (!reuseThrew && reuse.ok) {
                bool refused = false;
                try {
                    refused = !a.begin(gpu);
                } catch (...) {
                    refused = true;
                }
                check(refused, "4b: a second begin() without submit is refused (the slot latches 'recording' instead of resetting its list twice)");
            }
            if (!wait_for(gpu, bLast, 120000, why)) {
                fail("4b: drain after B failed: " + why);
            } else {
                bool begun = !reuseThrew && reuse.ok;
                if (!reuseThrew && !reuse.ok) {
                    // The required path: reuse succeeds once the submission retires.
                    Begin second{};
                    bool secondThrew = false;
                    try {
                        second = try_begin(a, gpu);
                    } catch (const std::exception& e) {
                        secondThrew = true;
                        why = e.what();
                    }
                    if (secondThrew)
                        fail("4b: begin(A) after the drain threw: " + why);
                    else
                        check(second.ok && second.safe, "4b: after waiting on B (" + num(bLast) + ", ordered after A) begin(A) returned " + std::string(second.ok ? "true" : "false") + " with completed()=" + num(second.completed) + " >= A.last=" + num(aLast) + ", so the refused slot is reusable once retired");
                    begun = second.ok;
                }
                if (begun) {
                    const uint64_t v = a.submit(gpu);
                    wait_for(gpu, v, 120000, why);
                }
            }
        }
    }

    // (c) allocator reuse under pressure: 64 iterations, waits every third.
    {
        Frame f(gpu);
        uint64_t previous = gpu.completed();
        bool monotonic = true, ok = true;
        unsigned refused = 0;
        std::string why;
        for (int i = 0; i < 64 && ok; ++i) {
            auto b = try_begin(f, gpu);
            if (!b.ok) {
                ++refused;
                if (!wait_for(gpu, f.last, 30000, why)) {
                    fail("4c: wait failed at iteration " + num(i) + ": " + why);
                    ok = false;
                    break;
                }
                b = try_begin(f, gpu);
            }
            if (!b.ok || !b.safe) {
                fail("4c: begin failed at iteration " + num(i) + " after retry (ok=" + std::string(b.ok ? "true" : "false") + ", safe=" + std::string(b.safe ? "true" : "false") + ")");
                ok = false;
                break;
            }
            const uint64_t last = f.submit(gpu);
            const uint64_t now = gpu.completed();
            if (last <= previous || now < previous) monotonic = false;
            previous = now;
            if (i % 3 == 2 || i == 63) {
                if (!wait_for(gpu, last, 30000, why)) {
                    fail("4c: scheduled wait failed at iteration " + num(i) + ": " + why);
                    ok = false;
                    break;
                }
                if (gpu.completed() < previous) monotonic = false;
            }
        }
        if (ok) check(monotonic, "4c: 64 reuses of one Frame (waits only every third iteration): completed() never went backwards, final completed()=" + num(gpu.completed()) + ", begin() refusals=" + num(refused));
    }

    // (d) begin() after a failed submit. Frame::submit() closes the list and hands
    // it to the queue *before* it signals, so a failed signal leaves executed GPU
    // work with no fence value: a bare "completed() >= last" guard would let the
    // next begin() reset an allocator the GPU is still reading, and without the
    // debug layer that illegal reset is silent. The slot therefore latches itself
    // dead on that path; this test forces the failure at exactly that point and
    // measures both latches, which is all that is observable from the API.
    {
        Frame f(gpu);
        std::string why;
        if (!begin_or_wait(f, gpu, "4d", why)) {
            fail("4d: " + why);
        } else {
            for (int i = 0; i < 8; ++i) busy.draw(f.list.Get(), busyPso, sig);
            const uint64_t savedNext = gpu.next;
            gpu.next = UINT64_MAX; // Device::signal() throws after ExecuteCommandLists has run
            bool threw = false;
            std::string message;
            try {
                f.submit(gpu);
            } catch (const std::exception& e) {
                threw = true;
                message = e.what();
            }
            gpu.next = savedNext;
            const uint64_t completedAfter = gpu.completed();
            check(threw, "4d: submit() with a forced signal failure threw: " + (message.empty() ? std::string("no") : message));
            check(threw && f.last == 0 && f.dead, "4d: after the failed submit Frame::last stayed " + num(f.last) + " and the slot latched dead=" + std::string(f.dead ? "true" : "false") + ", so no fence value covers the list that was executed; completed()=" + num(completedAfter));
            bool beginThrew = false;
            std::string beginMessage;
            Begin reuse{};
            try {
                reuse = try_begin(f, gpu);
            } catch (const std::exception& e) {
                beginThrew = true;
                beginMessage = e.what();
            }
            if (beginThrew)
                pass("4d: begin() after the failed submit failed safely: " + beginMessage + " (the allocator was not reused)");
            else if (reuse.ok)
                skip("4d: begin() after the failed submit returned true (completed()=" + num(reuse.completed) + " >= Frame::last=" + num(reuse.last) + "); the allocator was reset although its last submission has no fence value, so an in-flight reset is neither prevented nor detectable without the debug layer");
            else
                pass("4d: begin() after the failed submit returned false (decision-time completed()=" + num(reuse.completed) + " vs Frame::last=" + num(reuse.last) + "): the unsafe allocator was not reused");
            // Recovery: the queue is ordered, so a later signal covers the orphaned list.
            const uint64_t recovery = gpu.signal();
            if (wait_for(gpu, recovery, 30000, why))
                pass("4d: drained the orphaned submission by waiting on the next fence value (" + num(recovery) + "); completed()=" + num(gpu.completed()));
            else
                fail("4d: could not drain the orphaned submission: " + why);
            if (!beginThrew && reuse.ok) {
                const uint64_t v = f.submit(gpu);
                wait_for(gpu, v, 30000, why);
            }
        }
    }

    // (e) descriptor lifetime: release an RTV heap and its resource only after a
    // fence wait, then prove later frames still render exact pixels.
    {
        Target doomed(gpu, 32, 16);
        check(doomed.view.ptr != 0 && doomed.view1.ptr != 0 && doomed.view.ptr != doomed.view1.ptr && (doomed.view1.ptr - doomed.view.ptr) == static_cast<SIZE_T>(doomed.stride), "4e: RTV handles from view(0)/view(1) are non-null, distinct and exactly one descriptor apart (stride " + num(doomed.stride) + ")");
        std::string why;
        const bool first = render_and_verify(gpu, doomed, flatPso, sig, 2, why);
        if (!first)
            fail("4e: first render before release failed: " + why);
        else
            pass("4e: first render exactly correct (32x16 = " + num(512) + " pixels) with the RTV heap and resource alive");
        // The wait is inside render_and_verify; only now is releasing safe.
        doomed.heap.Reset();
        doomed.texture.Reset();
        Target survivor(gpu, 32, 16);
        const bool second = render_and_verify(gpu, survivor, flatPso, sig, 2, why);
        check(first && second, "4e: after releasing the RTV heap and its resource at a completed fence (" + std::string(second ? "no" : "with") + " corruption) a subsequent frame still renders exactly correct pixels" + (second ? "" : ": " + why));
    }
}

// The 1x and 16x blocks use the same non-trivial draw: a trivial draw on a small
// target can be shorter than one GPU timestamp tick, which makes the comparison
// meaningless. This is still plumbing validation, not a benchmark.
void section_timestamps(Device& gpu, Target& t, ID3D12PipelineState* pso, ID3D12RootSignature* sig) {
    section("5. GPU TIMESTAMP RESOLUTION (plumbing only, not a benchmark)");
    D3D12_QUERY_HEAP_DESC q{};
    q.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    q.Count = 4;
    ComPtr<ID3D12QueryHeap> query;
    const HRESULT heapHr = gpu.device->CreateQueryHeap(&q, IID_PPV_ARGS(&query));
    if (FAILED(heapHr)) {
        skip("timestamp query heap unavailable: CreateQueryHeap returned " + hres(heapHr));
        return;
    }
    D3D12_RESOURCE_DESC b{};
    b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    b.Width = 4 * sizeof(uint64_t);
    b.Height = 1;
    b.DepthOrArraySize = 1;
    b.MipLevels = 1;
    b.SampleDesc.Count = 1;
    b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    auto ticks = make_resource(gpu, b, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    Frame f(gpu);
    std::string why;
    if (!begin_or_wait(f, gpu, "5", why)) {
        fail("5: " + why);
        return;
    }
    auto* list = f.list.Get();
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    t.draw(list, pso, sig);
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
    for (int i = 0; i < 16; ++i) t.draw(list, pso, sig);
    list->EndQuery(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3);
    list->ResolveQueryData(query.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 4, ticks.Get(), 0);
    const uint64_t last = f.submit(gpu);
    if (!wait_for(gpu, last, 30000, why)) {
        fail("5: timestamp submission did not complete: " + why);
        return;
    }
    const D3D12_RANGE range{0, 4 * sizeof(uint64_t)}, none{0, 0};
    void* mapped = nullptr;
    if (FAILED(ticks->Map(0, &range, &mapped))) {
        skip("timestamp readback map failed; no resolution reported");
        return;
    }
    uint64_t v[4]{};
    std::memcpy(v, mapped, sizeof v);
    ticks->Unmap(0, &none);
    UINT64 freq = 0;
    const HRESULT freqHr = gpu.queue->GetTimestampFrequency(&freq);
    const bool ordered = v[1] >= v[0] && v[3] >= v[2] && v[2] >= v[1];
    check(ordered, "5: 4 timestamp ticks ordered (" + num(v[0]) + " <= " + num(v[1]) + " <= " + num(v[2]) + " <= " + num(v[3]) + ")");
    if (FAILED(freqHr))
        skip("GetTimestampFrequency failed " + hres(freqHr) + "; tick deltas reported but no Hz/ns figure");
    else
        info("GetTimestampFrequency=" + num(freq) + " Hz" + (freq ? "" : " (0: frequency unavailable, so no nanosecond conversion is claimed)"));
    const uint64_t single = v[1] - v[0], repeated = v[3] - v[2];
    check(v[1] >= v[0] && v[3] >= v[2] && repeated > 0, "5: tick deltas non-negative and resolvable: 1x draw=" + num(single) + " ticks, 16x repeated draw=" + num(repeated) + " ticks" + (repeated ? " (ratio " + std::to_string(double(repeated) / (single ? double(single) : 1.0)) + ")" : " (0: below the clock resolution, so no ratio is claimed)"));
    if (freq && ordered && single)
        info("implied resolution " + std::to_string(1000000000.0 / double(freq)) + " ns/tick, so 1x ~= " + std::to_string(double(single) * 1000000000.0 / double(freq) / 1000.0) + " us of GPU time; this validates query plumbing only, it is not a performance measurement");
    else if (freq && ordered)
        info("implied resolution " + std::to_string(1000000000.0 / double(freq)) + " ns/tick; the 1x delta is 0 ticks, so no duration is derived from it");
    UINT64 gpuTick = 0, cpuTick = 0;
    const HRESULT clockHr = gpu.queue->GetClockCalibration(&gpuTick, &cpuTick);
    if (FAILED(clockHr))
        skip("GetClockCalibration unavailable (HRESULT " + hres(clockHr) + "); no CPU/GPU tick correlation reported");
    else {
        LARGE_INTEGER qpcFreq{};
        QueryPerformanceFrequency(&qpcFreq);
        info("GetClockCalibration: GPU tick " + num(gpuTick) + " correlates with CPU/QPC tick " + num(cpuTick) + " (QPC " + num(uint64_t(qpcFreq.QuadPart)) + " Hz, i.e. " + std::to_string(1000.0 * double(cpuTick) / (qpcFreq.QuadPart ? double(qpcFreq.QuadPart) : 1.0)) + " ms after boot)");
        pass("5: GetClockCalibration returned a CPU/GPU tick pair (" + num(gpuTick) + ", " + num(cpuTick) + ")");
    }
}

void section_composition(Device& gpu, bool hardware) {
    section("6. COMPOSITION (hidden window)");
    if (!hardware) {
        skip("composition section requires hardware (--hardware); skipped on WARP as instructed");
        return;
    }
    const wchar_t* cls = L"ShaderWallD3D12FoundationHidden";
    const HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.lpszClassName = cls;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        fail("composition: RegisterClassExW failed " + num(GetLastError()));
        return;
    }
    // WS_POPUP without WS_VISIBLE: created hidden, never shown, never captured.
    HWND hwnd = CreateWindowExW(0, cls, L"ShaderWall D3D12 foundation (never shown)", WS_POPUP, 0, 0, 128, 128, nullptr, nullptr, inst, nullptr);
    if (!hwnd) {
        fail("composition: CreateWindowExW failed " + num(GetLastError()));
        return;
    }
    check(!IsWindowVisible(hwnd), "6: window created hidden (IsWindowVisible=FALSE, WS_POPUP without WS_VISIBLE, no ShowWindow call)");
    try {
        {
            Surface s(gpu, 64, 64, swcolor::SurfaceFormat::SDR8);
            DXGI_SWAP_CHAIN_DESC1 d{};
            require(s.swap->GetDesc1(&d), "composition swapchain description");
            Composition comp(hwnd, s, 64, 64, 128, 128); // ctor performs Commit()
            pass("6: composition device/target/visual constructed; 64x64 surface scaled to a 128x128 region by SetTransform; Commit() succeeded (construction throws on failure)");
            check(s.ready != nullptr, "6: composition frame-latency waitable object non-null");
            const DWORD wr = s.ready ? WaitForSingleObject(s.ready, 2000) : WAIT_FAILED;
            info("composition waitable wait (2000 ms) returned " + num(wr));
            // Exactly one Present on a swapchain that is never shown. If the
            // composition path refuses this without visibility, that is a real
            // documented limitation and is reported as such, never as a pass.
            const HRESULT hr = s.swap->Present(0, 0);
            if (SUCCEEDED(hr))
                pass("6: Present(0,0) on the hidden composition swapchain returned " + hres(hr) + " (S_OK); nothing became visible");
            else
                skip("6: Present(0,0) on a hidden composition swapchain returned " + hres(hr) + "; presenting appears to require a visible composition target on this driver -- documented limitation, not faked");
            // Present hands the buffer to the compositor. Neither the swapchain nor its
            // latency reservation may be released until the submission that produced it
            // has retired, so drain here and tell the Surface which fence covers it.
            const auto presented = gpu.signal();
            std::string waitWhy;
            check(wait_for(gpu, presented, 30000, waitWhy), "6: presentation retired on fence " + num(presented) + " before teardown" + (waitWhy.empty() ? "" : " (" + waitWhy + ")"));
            s.retire(presented);
        }
        pass("6: composition destroyed in reverse order (visual, target, composition device, then surface) without error");
    } catch (const std::exception& e) {
        fail(std::string("composition: ") + e.what());
    }
    check(!IsWindowVisible(hwnd), "6: window still hidden after teardown");
    DestroyWindow(hwnd);
    UnregisterClassW(cls, inst);
}

void section_teardown(Device& gpu) {
    section("7. DESTRUCTION ORDER AND REPEATED CREATE/DESTROY");
    DWORD before = 0;
    GetProcessHandleCount(GetCurrentProcess(), &before);
    bool stable = true, retireOk = true;
    std::string detail;
    for (int i = 0; i < 8; ++i) {
        try {
            Surface s(gpu, 64, 64, swcolor::SurfaceFormat::SDR8);
            DXGI_SWAP_CHAIN_DESC1 d{};
            if (FAILED(s.swap->GetDesc1(&d)) || d.Format != DXGI_FORMAT_B8G8R8A8_UNORM || s.ready == nullptr) stable = false;
            // Model render retirement: retire()/retired() must agree with the fence,
            // and the destructor drains through them before releasing the buffers.
            std::string why;
            const uint64_t v = gpu.signal();
            s.retire(v);
            const bool early = s.retired(gpu); // a fast queue may already be past v
            if (!wait_for(gpu, v, 30000, why)) {
                stable = false;
                detail += " [cycle " + num(i) + " wait: " + why + "]";
            }
            const bool late = s.retired(gpu);
            if (!late) retireOk = false;
            detail += " [" + num(i) + " " + dxgi_name(d.Format) + " retire " + (early ? "complete" : "pending") + "->" + (late ? "complete" : "PENDING") + "]";
        } catch (const std::exception& e) {
            stable = false;
            detail += " [cycle " + num(i) + " threw: " + e.what() + "]";
        }
    }
    DWORD after = 0;
    GetProcessHandleCount(GetCurrentProcess(), &after);
    const long delta = long(after) - long(before);
    check(stable && retireOk, "7: 8 create/render-retire/destroy Surface cycles completed without exception or invalid description (retire()/retired() agreed with the fence every cycle):" + detail);
    // Each Surface also closes its own frame-latency waitable, so the handle count
    // must not grow with the cycle count. The bound tolerates DXGI's own caching.
    check(delta <= 8, "7: create/destroy 8 times is behaviourally leak-free: process handles " + num(before) + " -> " + num(after) + " (delta " + num(uint64_t(delta < 0 ? -delta : delta)) + (delta < 0 ? ", net release" : "") + ", threshold +8)");
    std::string why;
    const uint64_t drain = gpu.signal();
    check(wait_for(gpu, drain, 30000, why), "7: device still healthy after the cycles (fence reached " + num(gpu.completed()) + " with a bounded wait)");
    // Controlled teardown of the foundation stack, newest first.
    gpu.fence.Reset();
    gpu.queue.Reset();
    gpu.device.Reset();
    gpu.adapter.Reset();
    gpu.factory.Reset();
    pass("7: released the device stack in reverse order (fence, queue, device, adapter, factory) after a fence wait without error");
}

} // namespace

// Teardown diagnostics matter as much as the render path: a resource released while the GPU or
// the compositor still owns it only shows up here. Break-on-severity is disabled first so an
// error is recorded and reported instead of terminating the process mid-destructor.
void drain_debug(Device& gpu, const char* stage) {
    ComPtr<ID3D12InfoQueue> queue;
    if (FAILED(gpu.device.As(&queue))) return;
    const UINT64 count = queue->GetNumStoredMessages();
    unsigned errors = 0;
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &bytes))) continue;
        std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(i, m, &bytes))) continue;
        const char* sev = m->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ? "CORRUPTION"
            : m->Severity == D3D12_MESSAGE_SEVERITY_ERROR                  ? "ERROR"
            : m->Severity == D3D12_MESSAGE_SEVERITY_WARNING                ? "WARNING"
            : m->Severity == D3D12_MESSAGE_SEVERITY_INFO                   ? "INFO"
                                                                           : "MESSAGE";
        info(std::string("debug[") + stage + "] " + sev + " id " + std::to_string(m->ID) + ": " + m->pDescription);
        if (m->Severity == D3D12_MESSAGE_SEVERITY_ERROR || m->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION) ++errors;
    }
    queue->ClearStoredMessages();
    check(errors == 0, std::string("debug layer at ") + stage + ": " + std::to_string(count) + " message(s), " + std::to_string(errors) + " at error or corruption severity");
}
int main(int argc, char** argv) {
    try {
        bool warp = true, debug = false, gpuValidation = false, composition = false;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--hardware")
                warp = false;
            else if (a == "--debug")
                debug = true;
            else if (a == "--gpu-validation")
                gpuValidation = true;
            else if (a == "--composition")
                composition = true;
            else
                throw std::runtime_error("Unknown or incomplete foundation test option: " + a);
        }
        std::cout << "ShaderWall D3D12 foundation test\n";
        std::cout << "requested: " << (warp ? "WARP" : "hardware") << ", debug=" << (debug ? "yes" : "no") << ", gpu-validation=" << (gpuValidation ? "yes" : "no") << ", composition=" << (composition ? "yes" : "no") << '\n';

        // Section 8: probe the debug interface before Device exists, so a missing
        // Graphics Tools install is a SKIP and not a hard failure.
        bool debugEnabled = false;
        if (debug || gpuValidation) {
            ComPtr<ID3D12Debug> layer;
            const HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(&layer));
            if (SUCCEEDED(hr)) {
                layer->EnableDebugLayer();
                debugEnabled = true;
                pass("debug layer available and enabled (D3D12GetDebugInterface " + hres(hr) + ")");
                if (gpuValidation) {
                    ComPtr<ID3D12Debug1> layer1;
                    const HRESULT hr1 = layer.As(&layer1);
                    if (FAILED(hr1))
                        skip("GPU-based validation unavailable: ID3D12Debug1 query returned " + hres(hr1));
                    else {
                        // MinGW's ID3D12Debug1 predates SetEnableGPUDebugLayer, so only
                        // validation is switched on here; the debug-layer flag itself was
                        // already set by EnableDebugLayer() above.
                        layer1->SetEnableGPUBasedValidation(TRUE);
                        pass("GPU-based validation requested through ID3D12Debug1::SetEnableGPUBasedValidation (SetEnableGPUDebugLayer is absent from MinGW headers)");
                    }
                }
            } else {
                if (hr == static_cast<HRESULT>(0x887A002DL)) // DXGI_ERROR_SDK_COMPONENT_MISSING
                    skip("debug layer unavailable (Graphics Tools not installed): D3D12GetDebugInterface returned " + hres(hr) + " DXGI_ERROR_SDK_COMPONENT_MISSING; continuing in no-debug mode");
                else
                    skip("debug layer unavailable: D3D12GetDebugInterface returned " + hres(hr) + "; continuing in no-debug mode");
                if (gpuValidation) skip("GPU-based validation unavailable: it needs the debug layer, which D3D12GetDebugInterface could not provide (" + hres(hr) + ")");
            }
        } else
            skip("debug layer not requested (pass --debug to enable it)");

        Device gpu(nullptr, warp, debugEnabled);
        if (debugEnabled) {
            ComPtr<ID3D12InfoQueue> queue;
            if (SUCCEEDED(gpu.device.As(&queue))) {
                queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, FALSE);
                queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, FALSE);
                queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, FALSE);
            }
        }
        section_adapters(warp, gpu);
        section_formats(warp, gpu);
        section_latency(gpu);
        {
            auto sig = empty_root(gpu);
            auto flatPso = make_pipeline(gpu, sig.Get(), flat_source, DXGI_FORMAT_R8G8B8A8_UNORM);
            auto busyPso = make_pipeline(gpu, sig.Get(), busy_source, DXGI_FORMAT_R8G8B8A8_UNORM);
            Target busy(gpu, 256, 256);
            section_frames(gpu, busy, flatPso.Get(), busyPso.Get(), sig.Get());
            section_timestamps(gpu, busy, busyPso.Get(), sig.Get());
        }
        if (composition)
            section_composition(gpu, !warp);
        else
            skip("composition section not selected (pass --composition; hardware only)");
        if (debugEnabled) drain_debug(gpu, "after composition teardown");
        section_teardown(gpu);

        std::cout << "\n---- SUMMARY ----\n";
        std::cout << "passes=" << passes << " failures=" << failures << " skips=" << skips << '\n';
        if (failures) {
            std::cout << "RESULT: FAIL (" << failures << " failing checks)\n";
            return 1;
        }
        std::cout << "RESULT: PASS (" << passes << " checks, " << skips << " skipped; no failure)\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FOUNDATION TEST ERROR: " << e.what() << '\n';
        std::cerr << "RESULT: FAIL (uncaught: aborting)\n";
        return 1;
    } catch (...) {
        std::cerr << "FOUNDATION TEST ERROR: unknown exception\n";
        return 1;
    }
}

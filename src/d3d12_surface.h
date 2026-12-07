#pragma once
#include "d3d12_device.h"
#include <d2d1.h>
#include <dcomp.h>
#include <array>
#include <sstream>
#include <stdexcept>
#include <string>

namespace sw12 {
inline const char* surface_name(swcolor::SurfaceFormat f) {
    switch (f) {
    case swcolor::SurfaceFormat::SDR8: return "SDR8";
    case swcolor::SurfaceFormat::SDR10: return "SDR10";
    case swcolor::SurfaceFormat::LinearSDR16: return "LinearSDR16";
    case swcolor::SurfaceFormat::ScRGB16: return "ScRGB16";
    case swcolor::SurfaceFormat::PQ10: return "PQ10";
    }
    return "unknown";
}
inline const char* space_name(DXGI_COLOR_SPACE_TYPE s) {
    switch (s) {
    case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709: return "RGB_FULL_G22_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709: return "RGB_FULL_G10_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020: return "RGB_FULL_G2084_NONE_P2020";
    default: return "other";
    }
}
// Each output owns its own swapchain, RTVs and latency reservation. The Device must outlive the
// Surface: the destructor drains GPU work recorded through retire(), so it needs the fence.
struct Surface {
    using Format = swcolor::SurfaceFormat;
    static constexpr UINT count = 2;
    // DXGI has no getter for the configured colour space, so it is recorded where it is set.
    // Without this the only evidence of the HDR transport would be the swapchain format.
    DXGI_COLOR_SPACE_TYPE colourSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    bool pqRefused = false;
    // Requested and actual are separate so a refused PQ request stays visible: presentation_changed
    // style comparisons need the request, and surface_attempt needs to know what was obtained.
    Device* owner;
    const Format requested;
    Format actual;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12DescriptorHeap> rtv;
    std::array<ComPtr<ID3D12Resource>, count> buffers;
    // Surface owns the latency handle and closes it once, here. Callers must not close it.
    HANDLE ready = nullptr;
    UINT stride = 0;
    // Fence value of the last submission that used these buffers; stage 0 never presents, so only
    // stage 1 populates it. Until then the destructor has nothing to drain.
    uint64_t retiring = 0;
    Surface(Device& gpu, UINT width, UINT height, Format format) : owner(&gpu), requested(format), actual(format) {
        if (!width || !height) throw std::runtime_error("Invalid composition size");
        for (;;) {
            DXGI_SWAP_CHAIN_DESC1 sc{};
            sc.Width = width;
            sc.Height = height;
            sc.Format = swcolor::fp16_surface(actual) ? swhdr::format : swcolor::packed_surface(actual) ? swhdr::pqFormat
                                                                                                        : DXGI_FORMAT_B8G8R8A8_UNORM;
            sc.SampleDesc.Count = 1;
            sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sc.BufferCount = count;
            sc.Scaling = DXGI_SCALING_STRETCH;
            sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            sc.AlphaMode = swcolor::packed_surface(actual) ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED;
            sc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
            ComPtr<IDXGISwapChain1> candidate;
            const auto hr = gpu.factory->CreateSwapChainForComposition(gpu.queue.Get(), &sc, nullptr, &candidate);
            if (actual == Format::PQ10) {
                if (FAILED(hr) && !swhdr::unsupported_pq(hr)) require(hr, "D3D12 PQ composition");
                if (FAILED(hr) || !swhdr::configure_pq(candidate.Get())) {
                    pqRefused = true;
                    actual = Format::ScRGB16;
                    continue;
                }
                colourSpace = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            } else {
                require(hr, "D3D12 composition swapchain");
                if (swcolor::fp16_surface(actual)) {
                    swhdr::configure(candidate.Get());
                    colourSpace = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
                }
            }
            require(candidate.As(&swap), "D3D12 swapchain3");
            // A silent format substitution would invalidate the encoding the shader writes.
            DXGI_SWAP_CHAIN_DESC1 retained{};
            require(swap->GetDesc1(&retained), "D3D12 swapchain description");
            if (retained.Format != sc.Format) throw std::runtime_error("D3D12 swapchain did not retain the requested format");
            if (actual == Format::SDR10) {
                constexpr auto space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
                UINT support = 0;
                require(swap->CheckColorSpaceSupport(space, &support), "D3D12 SDR10 support");
                if (!(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) throw std::runtime_error("10-bit SDR presentation unsupported");
                require(swap->SetColorSpace1(space), "D3D12 SDR10 colour space");
            }
            break;
        }
        require(swap->SetMaximumFrameLatency(1), "D3D12 frame latency");
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = count;
        require(gpu.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)), "D3D12 swapchain RTV heap");
        stride = gpu.device->GetDescriptorHandleIncrementSize(heap.Type);
        for (UINT i = 0; i < count; ++i) {
            require(swap->GetBuffer(i, IID_PPV_ARGS(&buffers[i])), "D3D12 swap buffer");
            gpu.device->CreateRenderTargetView(buffers[i].Get(), nullptr, view(i));
        }
        ready = swap->GetFrameLatencyWaitableObject();
        if (!ready) throw std::runtime_error("D3D12 missing frame latency handle");
    }
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface() {
        // Destroying back buffers or the RTV heap under in-flight GPU work corrupts silently on
        // release builds. A removed device makes the wait throw and a destructor must still finish,
        // so that failure is dropped here.
        if (owner && retiring) {
            try {
                owner->wait(retiring);
            } catch (...) {
            }
        }
        if (ready) CloseHandle(ready);
    }
    // One line of transport evidence: what was requested, what the compositor actually gave back,
    // the retained DXGI format, the configured colour space, and why a request changed. DXGI has no
    // getter for the colour space, so it is recorded where it is set.
    std::string diagnostics(float whiteNits = 0, float peakNits = 0) const {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        UINT latency = 0;
        const bool haveDesc = swap && SUCCEEDED(swap->GetDesc1(&desc));
        if (swap) swap->GetMaximumFrameLatency(&latency);
        std::ostringstream out;
        out << "requested=" << surface_name(requested) << " effective=" << surface_name(actual) << " format=" << (haveDesc ? unsigned(desc.Format) : 0u)
            << " alpha=" << (haveDesc ? unsigned(desc.AlphaMode) : 0u) << " buffers=" << (haveDesc ? desc.BufferCount : 0u) << " latency=" << latency
            << " colourspace=" << space_name(colourSpace) << " whiteNits=" << whiteNits << " peakNits=" << peakNits
            << " fallback=" << (pqRefused ? "packed-PQ-refused->ScRGB16" : requested != actual ? "request-changed"
                                                                                               : "none");
        return out.str();
    }
    // Record the fence value covering the last submission that wrote these buffers.
    void retire(uint64_t value) {
        if (value > retiring) retiring = value;
    }
    bool retired(Device& gpu) const { return !retiring || gpu.completed() >= retiring; }
    D3D12_CPU_DESCRIPTOR_HANDLE view(UINT i) const {
        if (i >= count) throw std::runtime_error("D3D12 surface view index out of range");
        auto h = rtv->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T(i) * stride;
        return h;
    }
    UINT index() const {
        const auto i = swap->GetCurrentBackBufferIndex();
        if (i >= count) throw std::runtime_error("D3D12 surface back buffer index out of range");
        return i;
    }
};
// The composition device is used only for visuals, not for creating drawing surfaces.
struct Composition {
    ComPtr<IDCompositionDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    explicit Composition(HWND hwnd, Surface& surface, UINT w, UINT h, UINT outputW, UINT outputH) {
        require(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&device)), "D3D12 composition device");
        require(device->CreateTargetForHwnd(hwnd, TRUE, &target), "D3D12 composition target");
        require(device->CreateVisual(&visual), "D3D12 composition visual");
        require(visual->SetContent(surface.swap.Get()), "D3D12 composition content");
        D2D_MATRIX_3X2_F m{};
        m._11 = float(outputW) / w;
        m._22 = float(outputH) / h;
        require(visual->SetTransform(m), "D3D12 composition transform");
        require(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR), "D3D12 composition interpolation");
        require(target->SetRoot(visual.Get()), "D3D12 composition root");
        require(device->Commit(), "D3D12 composition commit");
    }
    Composition(const Composition&) = delete;
    Composition& operator=(const Composition&) = delete;
    ~Composition() {
        if (target && device) {
            target->SetRoot(nullptr);
            device->Commit();
        }
    }
};
}

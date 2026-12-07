#pragma once
#include "d3d12_device.h"
#include <d2d1.h>
#include <dcomp.h>
#include <array>

namespace sw12 {
// Each output owns its own swapchain, RTVs and latency reservation.
// The caller must retire GPU use before destroying or replacing this object.
struct Surface {
    using Format = swcolor::SurfaceFormat;
    static constexpr UINT count = 2;
    Format actual;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12DescriptorHeap> rtv;
    std::array<ComPtr<ID3D12Resource>, count> buffers;
    HANDLE ready = nullptr;
    UINT stride = 0;
    Surface(Device& gpu, UINT width, UINT height, Format format) : actual(format) {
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
                    actual = Format::ScRGB16;
                    continue;
                }
            } else {
                require(hr, "D3D12 composition swapchain");
                if (swcolor::fp16_surface(actual)) swhdr::configure(candidate.Get());
            }
            require(candidate.As(&swap), "D3D12 swapchain3");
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
    ~Surface() {
        if (ready) CloseHandle(ready);
    }
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    D3D12_CPU_DESCRIPTOR_HANDLE view(UINT i) const {
        auto h = rtv->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T(i) * stride;
        return h;
    }
    UINT index() const { return swap->GetCurrentBackBufferIndex(); }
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
    ~Composition() {
        if (target) {
            target->SetRoot(nullptr);
            device->Commit();
        }
    }
};
}

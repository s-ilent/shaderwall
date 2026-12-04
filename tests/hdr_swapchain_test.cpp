// Real hardware, no HWND, no desktop capture or mode changes. Checks construction and tagging,
// not whether DWM and the physical display reproduce the values.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include "hdr_output.h"
using Microsoft::WRL::ComPtr;
using swhdr::require;
int main() {
    try {
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
        require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "hardware device");
        ComPtr<IDXGIDevice> dx;
        require(dev.As(&dx), "DXGI device");
        ComPtr<IDXGIAdapter> adapter;
        require(dx->GetAdapter(&adapter), "adapter");
        ComPtr<IDXGIFactory2> factory;
        require(adapter->GetParent(IID_PPV_ARGS(&factory)), "factory");
        DXGI_SWAP_CHAIN_DESC1 sc{};
        sc.Width = 64;
        sc.Height = 64;
        sc.Format = swhdr::format;
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.Scaling = DXGI_SCALING_STRETCH;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        sc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        ComPtr<IDXGISwapChain1> swap;
        require(factory->CreateSwapChainForComposition(dev.Get(), &sc, nullptr, &swap), "FP16 composition swapchain");
        swhdr::configure(swap.Get());
        ComPtr<IDXGISwapChain2> s2;
        require(swap.As(&s2), "swapchain2");
        require(s2->SetMaximumFrameLatency(1), "frame latency");
        HANDLE ready = s2->GetFrameLatencyWaitableObject();
        if (!ready) throw std::runtime_error("Missing frame latency handle");
        CloseHandle(ready);
        ComPtr<ID3D11Texture2D> buffer;
        require(swap->GetBuffer(0, IID_PPV_ARGS(&buffer)), "FP16 swap buffer");
        D3D11_TEXTURE2D_DESC desc{};
        buffer->GetDesc(&desc);
        if (desc.Format != swhdr::format) throw std::runtime_error("Backbuffer format mismatch");
        ComPtr<ID3D11RenderTargetView> rtv;
        require(dev->CreateRenderTargetView(buffer.Get(), nullptr, &rtv), "FP16 RTV");
        std::cout << "PASS: hardware FP16 composition swapchain created and scRGB tag accepted; no window or presentation\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "HDR swapchain: " << e.what() << '\n';
        return 1;
    }
}

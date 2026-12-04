#pragma once
// Native DWM scRGB presentation. No HDR metadata or display mode changes.
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <string>
#include <stdexcept>
#include <iostream>
#include <utility>
namespace swhdr {
using Microsoft::WRL::ComPtr;
inline void require(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
inline constexpr DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
inline constexpr DXGI_COLOR_SPACE_TYPE space = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
inline constexpr bool hdr_active(DXGI_COLOR_SPACE_TYPE cs) { return cs == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020; }
inline void configure(IDXGISwapChain1* swap) {
    ComPtr<IDXGISwapChain3> chain;
    require(swap->QueryInterface(IID_PPV_ARGS(&chain)), "HDR swapchain interface");
    UINT support = 0;
    require(chain->CheckColorSpaceSupport(space, &support), "scRGB color-space support");
    if (!(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) throw std::runtime_error("scRGB presentation unsupported; use SDR mode");
    require(chain->SetColorSpace1(space), "SetColorSpace1(scRGB)");
    DXGI_SWAP_CHAIN_DESC1 desc{};
    require(chain->GetDesc1(&desc), "HDR swapchain description");
    if (desc.Format != format) throw std::runtime_error("HDR swapchain did not retain FP16 format");
}
// Inspect the chosen GDI display, not the default rendering adapter's first output.
// Refresh the factory if DXGI signals topology/state changes. No per-frame queries.
class MonitorProbe {
    std::wstring name;
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIOutput6> output;
    void locate() {
        output.Reset();
        factory.Reset();
        require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "HDR output factory");
        for (UINT a = 0;; ++a) {
            ComPtr<IDXGIAdapter1> adapter;
            HRESULT hr = factory->EnumAdapters1(a, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            require(hr, "HDR adapter enumeration");
            for (UINT i = 0;; ++i) {
                ComPtr<IDXGIOutput> candidate;
                hr = adapter->EnumOutputs(i, &candidate);
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                require(hr, "HDR output enumeration");
                DXGI_OUTPUT_DESC d{};
                require(candidate->GetDesc(&d), "HDR output description");
                if (d.AttachedToDesktop && name == d.DeviceName) {
                    require(candidate.As(&output), "IDXGIOutput6");
                    return;
                }
            }
        }
        throw std::runtime_error("Selected monitor not found in DXGI outputs");
    }

  public:
    explicit MonitorProbe(std::wstring display) : name(std::move(display)) {}
    DXGI_OUTPUT_DESC1 read() {
        if (!factory || !factory->IsCurrent() || !output) locate();
        DXGI_OUTPUT_DESC1 d{};
        require(output->GetDesc1(&d), "Advanced color output description");
        if (!d.AttachedToDesktop || name != d.DeviceName) throw std::runtime_error("Selected HDR output changed; restart ShaderWall");
        return d;
    }
    static void print(const DXGI_OUTPUT_DESC1& d) { std::wcout << L"Output " << d.DeviceName << L": HDR active=" << (hdr_active(d.ColorSpace) ? L"yes" : L"no") << L", DXGI color space=" << unsigned(d.ColorSpace) << L", bits/channel=" << d.BitsPerColor << L", reported min/max/full-frame nits=" << d.MinLuminance << L"/" << d.MaxLuminance << L"/" << d.MaxFullFrameLuminance << L'\n'; }
    void verify(bool verbose = false) {
        auto d = read();
        if (verbose) print(d);
        if (!hdr_active(d.ColorSpace)) throw std::runtime_error("Windows HDR is not active on the selected monitor; enable it or omit --hdr");
    }
};
}

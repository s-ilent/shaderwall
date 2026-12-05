#pragma once
// Native DWM scRGB presentation and read-only display colour metadata.
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <string>
#include <stdexcept>
#include <iostream>
#include <utility>
#include <optional>
#include <vector>
#include <windows.h>
#include "display_color.h"
namespace swhdr {
using Microsoft::WRL::ComPtr;
inline void require(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
inline constexpr DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
inline constexpr DXGI_COLOR_SPACE_TYPE space = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
inline constexpr auto pqFormat = DXGI_FORMAT_R10G10B10A2_UNORM;
inline constexpr auto pqSpace = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
inline bool unsupported_pq(HRESULT hr) {
    return hr == DXGI_ERROR_UNSUPPORTED || hr == DXGI_ERROR_INVALID_CALL || hr == E_INVALIDARG || hr == E_NOINTERFACE || hr == E_NOTIMPL;
}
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
inline bool configure_pq(IDXGISwapChain1* swap) {
    ComPtr<IDXGISwapChain3> chain;
    HRESULT hr = swap->QueryInterface(IID_PPV_ARGS(&chain));
    if (unsupported_pq(hr)) return false;
    require(hr, "PQ swapchain interface");
    UINT support = 0;
    hr = chain->CheckColorSpaceSupport(pqSpace, &support);
    if (unsupported_pq(hr)) return false;
    require(hr, "PQ colour-space support");
    if (!(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) return false;
    hr = chain->SetColorSpace1(pqSpace);
    if (unsupported_pq(hr)) return false;
    require(hr, "SetColorSpace1(PQ Rec.2020)");
    DXGI_SWAP_CHAIN_DESC1 desc{};
    require(chain->GetDesc1(&desc), "PQ swapchain description");
    return desc.Format == pqFormat && desc.AlphaMode == DXGI_ALPHA_MODE_IGNORE;
}
// Resolve the DXGI GDI view to exactly one active DisplayConfig target. A cloned
// view has no unique physical target: do not borrow one monitor's white level.
inline std::optional<DISPLAYCONFIG_PATH_TARGET_INFO> unique_target(const std::wstring& name) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || !pathCount || pathCount > 4096 || modeCount > 16384) return {};
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (result == ERROR_INSUFFICIENT_BUFFER) continue;
        if (result != ERROR_SUCCESS) return {};
        std::optional<DISPLAYCONFIG_PATH_TARGET_INFO> target;
        for (UINT32 i = 0; i < pathCount; ++i) {
            const auto& p = paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof source;
            source.header.adapterId = p.sourceInfo.adapterId;
            source.header.id = p.sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) return {};
            if (CompareStringOrdinal(name.c_str(), -1, source.viewGdiDeviceName, -1, TRUE) != CSTR_EQUAL) continue;
            if (target) return {};
            target = p.targetInfo;
        }
        return target;
    }
    return {};
}
// Windows 11 Advanced Color Info 2 (request 15). Keep the packet local so older
// Windows 10 SDKs can still build; unsupported OS versions return an error.
struct AdvancedColorInfo2 {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    UINT32 flags, encoding, bitsPerColorChannel, activeColorMode;
};
static_assert(sizeof(AdvancedColorInfo2) == 36);
inline swcolor::Report color_report(const DXGI_OUTPUT_DESC1& d, const std::wstring& name) {
    swcolor::Report r;
    r.mode = hdr_active(d.ColorSpace) ? swcolor::Mode::HDR : swcolor::Mode::UnknownSDR;
    r.peakNits = d.MaxLuminance;
    r.minNits = d.MinLuminance;
    r.fullFrameNits = d.MaxFullFrameLuminance;
    r.primaries = {{d.RedPrimary[0], d.RedPrimary[1]}, {d.GreenPrimary[0], d.GreenPrimary[1]}, {d.BluePrimary[0], d.BluePrimary[1]}, {d.WhitePoint[0], d.WhitePoint[1]}};
    r.bitDepth = d.BitsPerColor;
    if (auto target = unique_target(name)) {
        AdvancedColorInfo2 info{};
        info.header.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(15);
        info.header.size = sizeof info;
        info.header.adapterId = target->adapterId;
        info.header.id = target->id;
        if (DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS) {
            switch (info.activeColorMode) {
            case 0: r.mode = swcolor::Mode::SDR; break;
            case 1: r.mode = swcolor::Mode::WCG; break;
            case 2: r.mode = swcolor::Mode::HDR; break;
            default: break;
            }
        }
        if (r.mode == swcolor::Mode::HDR) {
            DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
            white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
            white.header.size = sizeof white;
            white.header.adapterId = target->adapterId;
            white.header.id = target->id;
            if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS) r.whiteNits = swcolor::windows_white_nits(white.SDRWhiteLevel);
        }
    }
    return r;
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
    swcolor::DisplayDescription read_color() { return swcolor::describe(color_report(read(), name)); }
    swcolor::DisplayDescription read_target(bool hdrOutput) {
        DXGI_OUTPUT_DESC1 raw{};
        try {
            raw = read();
        } catch (const std::runtime_error&) {
            if (hdrOutput) throw;
            return swcolor::describe({});
        }
        if (hdrOutput && !hdr_active(raw.ColorSpace)) throw std::runtime_error("Windows HDR is not active on the selected monitor; enable it or omit --hdr");
        return swcolor::presentation_display(swcolor::describe(color_report(raw, name)), hdrOutput);
    }
    // Unlike read_target(), an HDR preference does not require an HDR display.
    // A failed HDR-capable probe is not evidence that Windows disabled HDR.
    swcolor::Presentation read_presentation(bool allowHDR, bool highPrecisionSDR, bool preview = false, bool preferPackedHDR = false) {
        if (preview) return swcolor::select_presentation({}, false, false, true);
        return swcolor::select_presentation(allowHDR ? read_color() : read_target(false), allowHDR, highPrecisionSDR, false, preferPackedHDR);
    }
    void print_color() {
        const auto raw = read();
        print(raw);
        const auto d = swcolor::describe(color_report(raw, name));
        const auto info = swcolor::shader_info(d);
        std::wcout << L"Display mode: " << swcolor::mode_name(d.mode)
                   << L", reference white: " << info.whiteNits << L" nits" << ((d.validFields & swcolor::WhiteKnown) ? L" (OS)" : L" (nominal/fallback)")
                   << L", effective peak: " << info.peakNits << L" nits, headroom: " << info.headroom << L"x"
                   << L", valid metadata mask: " << d.validFields << L'\n';
        const auto& p = d.primaries;
        std::wcout << L"Primaries xy R(" << p.red.x << L"," << p.red.y << L") G(" << p.green.x << L"," << p.green.y << L") B(" << p.blue.x << L"," << p.blue.y << L") W(" << p.white.x << L"," << p.white.y << L")"
                   << ((d.validFields & swcolor::PrimariesKnown) ? L" (OS)" : L" (Rec.709 fallback)") << L'\n';
    }
    void verify(bool verbose = false) {
        auto d = read();
        if (verbose) print(d);
        if (!hdr_active(d.ColorSpace)) throw std::runtime_error("Windows HDR is not active on the selected monitor; enable it or omit --hdr");
    }
};
}

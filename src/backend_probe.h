#pragma once
// Capability preflight, separated from the command that prints it. The Direct3D 12 build reuses
// sw12::backend_check; the Direct3D 11 build answers for its own backend so the host needs no
// branch around the command.
#include "backend_pool.h"
#ifdef SW_D3D12_EXPERIMENT
#include "d3d12_backend_check.h"
#else
#include <d3d11.h>
#include <dxgi1_6.h>
#include <iostream>
#include <stdexcept>
#endif
namespace swprobe {
inline int run() {
#ifdef SW_D3D12_EXPERIMENT
    return sw12::backend_check();
#else
    std::cout << "backend=d3d11-dxbc\n";
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) throw std::runtime_error("Backend check factory");
    unsigned adapters = 0, outputs = 0;
    for (UINT a = 0;; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapters1(a, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) throw std::runtime_error("Backend check adapter");
        unsigned attached = 0;
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIOutput> output;
            const auto oh = adapter->EnumOutputs(i, &output);
            if (oh == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(oh)) throw std::runtime_error("Backend check output");
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc))) throw std::runtime_error("Backend check output description");
            if (desc.AttachedToDesktop) ++attached;
        }
        if (!attached) continue;
        D3D_FEATURE_LEVEL level{};
        ComPtr<ID3D11Device> device;
        if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, &level, nullptr)))
            throw std::runtime_error("Backend check D3D11 device");
        std::cout << "adapter=attached outputs=" << attached << " feature=0x" << std::hex << static_cast<unsigned long>(level) << std::dec << '\n';
        ++adapters;
        outputs += attached;
    }
    if (!outputs) throw std::runtime_error("Backend check: no attached desktop outputs");
    std::cout << "preflight=pass adapters=" << adapters << " outputs=" << outputs << '\n';
    return 0;
#endif
}
} // namespace swprobe

#pragma once
// Called only for the explicit --backend-check command. No desktop/profile writes,
// no WARP substitution, no presentation or resident queue.
#include "d3d12_device.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_runtime.h"
#endif
#include <iostream>
namespace sw12 {
inline int backend_check() {
#ifdef SW_DXC_EXPERIMENT
    std::cout << "backend=d3d12-dxil\n";
    const auto shader = swdxc::runtime().compile("float4 main():SV_Target{return float4(0,0,0,1);}", "ps_6_0");
    swdxc::runtime().validate(shader);
#else
    std::cout << "backend=d3d12-dxbc\n";
#endif
    ComPtr<IDXGIFactory1> factory;
    require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "Backend check factory");
    unsigned adapters = 0, outputs = 0;
    for (UINT a = 0;; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapters1(a, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        require(hr, "Backend check adapter");
        unsigned attached = 0;
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIOutput> output;
            const auto oh = adapter->EnumOutputs(i, &output);
            if (oh == DXGI_ERROR_NOT_FOUND) break;
            require(oh, "Backend check output");
            DXGI_OUTPUT_DESC desc{};
            require(output->GetDesc(&desc), "Backend check output description");
            if (desc.AttachedToDesktop) ++attached;
        }
        if (!attached) continue;
        DXGI_ADAPTER_DESC1 desc{};
        require(adapter->GetDesc1(&desc), "Backend check adapter description");
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) throw std::runtime_error("Backend check: attached software adapter unsupported");
        ComPtr<ID3D12Device> device;
        require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "Backend check D3D12 device");
        std::cout << "adapter=" << std::hex << static_cast<unsigned long>(desc.AdapterLuid.HighPart) << ':' << desc.AdapterLuid.LowPart << std::dec << " outputs=" << attached;
#ifdef SW_DXC_EXPERIMENT
        const auto caps = swdxc::capabilities(device.Get());
        std::cout << " sm=0x" << std::hex << caps.shaderModel << std::dec;
        if (!caps.sm6()) throw std::runtime_error("Backend check: attached adapter lacks SM6.0");
#endif
        std::cout << '\n';
        ++adapters;
        outputs += attached;
    }
    if (!outputs) throw std::runtime_error("Backend check: no attached desktop outputs");
    std::cout << "preflight=pass adapters=" << adapters << " outputs=" << outputs << '\n';
    return 0;
}
}

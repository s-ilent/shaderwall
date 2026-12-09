#pragma once
// The renderer and adapter-device types the multi-output controller drives, plus the shared
// adapter device pool. Backend selection stays compile time; only this header knows which backend
// is compiled in.
#include "renderer.h"
#include "renderer_error.h"
#include "shader_toolchain.h"
#include <dxgi1_6.h>
#include <memory>
#include <utility>
#ifdef SW_D3D12_EXPERIMENT
#include "d3d12_backend_check.h"
#include "d3d12_batch_policy.h"
#include "d3d12_single.h"
#endif
namespace swbackend {
enum class Backend { D3D12,
    D3D11 };
inline const char* backend_label(Backend v) { return v == Backend::D3D12 ? "Direct3D 12" : "Direct3D 11"; }
inline const char* backend_compiler(Backend v) { return v == Backend::D3D12 ? "DXC" : "FXC"; }
inline swshader::Toolchain backend_toolchain(Backend v) { return swshader::toolchain_for(v == Backend::D3D12); }
// The multi-output renderer is a single backend for the whole process, so its
// toolchain follows whichever renderer this build compiled into it.
inline swshader::Toolchain multi_toolchain() {
#ifdef SW_D3D12_EXPERIMENT
    return swshader::Toolchain::Dxc;
#else
    return swshader::Toolchain::Fxc;
#endif
}
#ifdef SW_D3D12_EXPERIMENT
inline std::unique_ptr<sw12::SingleRenderer> make_d3d12(HWND h, UINT w, UINT ht, UINT ow, UINT oh, bool inst,
    swcolor::SurfaceFormat f, const std::wstring& mon, bool adaptive, bool debug) {
    return std::make_unique<sw12::SingleRenderer>(h, w, ht, ow, oh, inst, f, mon, adaptive, debug);
}
#endif
inline std::unique_ptr<Renderer> make_d3d11(HWND h, UINT w, UINT ht, UINT ow, UINT oh, bool inst,
    swcolor::SurfaceFormat f, bool adaptive) {
    return std::make_unique<Renderer>(h, w, ht, ow, oh, inst, f, std::shared_ptr<SharedGpu>{}, adaptive);
}
using GpuKey = std::pair<LONG, DWORD>;
#ifdef SW_D3D12_EXPERIMENT
using MultiRenderer = sw12::SingleRenderer;
using MultiGpu = sw12::AdapterGpu;
inline bool gpu_healthy(const MultiGpu& gpu) { return !gpu.poisoned && SUCCEEDED(gpu.device->GetDeviceRemovedReason()); }
#else
using MultiRenderer = Renderer;
using MultiGpu = SharedGpu;
inline bool gpu_healthy(const MultiGpu& gpu) { return SUCCEEDED(gpu.dev->GetDeviceRemovedReason()); }
#endif
// The debug device flag selects a creation mode, not a renderer type.
inline bool multiDebug = false;
// One device per adapter, shared by every output on it. A backend decides what "still healthy"
// and "create" mean, so the pool body lives here rather than in the controller.
struct Pool {
#ifdef SW_D3D12_EXPERIMENT
    sw12::AdapterPool<GpuKey, MultiGpu> devices;
    std::shared_ptr<MultiGpu> acquire(const GpuKey& key, IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& info) {
        return devices.get(key, gpu_healthy, [&] {
            auto gpu = std::make_shared<MultiGpu>(adapter, multiDebug);
            std::wcout << L"Shared D3D12 adapter device: " << info.Description << L'\n';
            return gpu;
        });
    }
#else
    std::map<GpuKey, std::weak_ptr<MultiGpu>> devices;
    std::shared_ptr<MultiGpu> acquire(const GpuKey& key, IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& info) {
        auto old = devices[key].lock();
        if (old && gpu_healthy(*old)) return old;
        auto gpu = std::make_shared<MultiGpu>(adapter);
        devices[key] = gpu;
        std::print("Shared adapter device: {}\n", swcon::narrow(info.Description));
        return gpu;
    }
#endif
};
} // namespace swbackend

#pragma once
// The renderer and adapter-device types the multi-output controller drives, plus the shared
// adapter device pool. Backend selection stays compile time; only this header knows which backend
// is compiled in.
#include "renderer.h"
#include "renderer_error.h"
#include <dxgi1_6.h>
#include <memory>
#include <utility>
#ifdef SW_D3D12_EXPERIMENT
#include "d3d12_backend_check.h"
#include "d3d12_batch_policy.h"
#include "d3d12_single.h"
#endif
namespace swbackend {
using GpuKey = std::pair<LONG, DWORD>;
#ifdef SW_D3D12_EXPERIMENT
using SingleOutputRenderer = sw12::SingleRenderer;
using MultiRenderer = sw12::SingleRenderer;
using MultiGpu = sw12::AdapterGpu;
inline bool gpu_healthy(const MultiGpu& gpu) { return !gpu.poisoned && SUCCEEDED(gpu.device->GetDeviceRemovedReason()); }
#else
using SingleOutputRenderer = Renderer;
using MultiRenderer = Renderer;
using MultiGpu = SharedGpu;
inline bool gpu_healthy(const MultiGpu& gpu) { return SUCCEEDED(gpu.dev->GetDeviceRemovedReason()); }
#endif
// The debug device flag selects a creation mode, not a renderer type.
inline bool multiDebug = false;
// The single-output renderer takes a different constructor per backend: Direct3D 12 takes the
// monitor path, the adaptive flag and the debug flag, Direct3D 11 takes the shared GPU handle.
inline std::unique_ptr<SingleOutputRenderer> make_single_output(HWND hwnd, UINT width, UINT height, UINT outputW,
    UINT outputH, bool instrument, swcolor::SurfaceFormat format, const std::wstring& monitor, bool adaptive, bool debug) {
#ifdef SW_D3D12_EXPERIMENT
    return std::make_unique<SingleOutputRenderer>(hwnd, width, height, outputW, outputH, instrument, format, monitor, adaptive, debug);
#else
    (void)monitor;
    (void)debug;
    return std::make_unique<SingleOutputRenderer>(hwnd, width, height, outputW, outputH, instrument, format, std::shared_ptr<SharedGpu>{}, adaptive);
#endif
}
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

#pragma once
// Backend-neutral operations on the renderer a controller drives.
//
// The two renderers keep their own graphics models and resource types. This header only names the
// narrow surface the host actually needs, so call sites stop reaching into backend-specific
// members. Selection is still compile time; nothing here chooses a backend.
#include "renderer.h"
#include <memory>
#ifdef SW_D3D12_EXPERIMENT
#include "d3d12_single.h"
#endif
namespace swops {
// --- Direct3D 11 ---
inline const swstatic::Latch& cadence(const Renderer& r) { return r.cadence; }
inline UINT width(const Renderer& r) { return r.w; }
inline UINT height(const Renderer& r) { return r.h; }
inline swcolor::SurfaceFormat surface(const Renderer& r) { return r.surface; }
inline swcolor::SurfaceFormat requested_surface(const Renderer& r) { return r.requestedSurface; }
inline const LUID& adapter_luid(const Renderer& r) { return r.desc.AdapterLuid; }
inline const DXGI_ADAPTER_DESC& adapter_desc(const Renderer& r) { return r.desc; }
inline HRESULT device_removed_reason(const Renderer& r) { return r.dev->GetDeviceRemovedReason(); }
inline bool device_removed(const Renderer& r) { return FAILED(device_removed_reason(r)); }
inline bool has_surface(const Renderer& r) { return bool(r.swap); }
inline bool presented(const Renderer& r) { return r.cadence.presented; }
inline void timing_reset(Renderer& r) { r.timing.reset(); }
inline bool timing_valid(const Renderer& r) { return r.timing && r.timing->valid; }
inline bool has_timing(const Renderer& r) { return bool(r.timing); }
// Read-only view of the submission timing counters the benchmark records.
struct TimingCounters {
    unsigned skipped = 0, rejected = 0, pending = 0;
};
inline TimingCounters timing_counters(const Renderer& r) {
    if (!r.timing) return {};
    return {r.timing->skipped, r.timing->rejected, r.timing->pending()};
}
inline void enable_timing(Renderer& r) { r.timing = std::make_unique<GpuTiming>(r.dev.Get()); }
inline void reset_timing_counters(Renderer& r) {
    if (!r.timing) return;
    r.timing->skipped = 0;
    r.timing->rejected = 0;
}
template <class F, class P>
inline void poll_timing(Renderer& r, F f, P p) {
    if (r.timing) r.timing->poll(r.ctx.Get(), f, p);
}
template <class F>
inline void poll_timing(Renderer& r, F f) {
    if (r.timing) r.timing->poll(r.ctx.Get(), f);
}
inline bool has_graph(const Renderer& r) { return bool(r.graph); }
#ifdef SW_D3D12_EXPERIMENT
// --- Direct3D 12 ---
inline const swstatic::Latch& cadence(const sw12::SingleRenderer& r) { return r.cadence; }
inline UINT width(const sw12::SingleRenderer& r) { return r.w; }
inline UINT height(const sw12::SingleRenderer& r) { return r.h; }
inline swcolor::SurfaceFormat surface(const sw12::SingleRenderer& r) { return r.surface; }
inline swcolor::SurfaceFormat requested_surface(const sw12::SingleRenderer& r) { return r.requestedSurface; }
inline const LUID& adapter_luid(const sw12::SingleRenderer& r) { return r.desc.AdapterLuid; }
inline const DXGI_ADAPTER_DESC& adapter_desc(const sw12::SingleRenderer& r) { return r.desc; }
inline HRESULT device_removed_reason(const sw12::SingleRenderer& r) { return r.dev->GetDeviceRemovedReason(); }
inline bool device_removed(const sw12::SingleRenderer& r) { return FAILED(device_removed_reason(r)); }
inline bool has_surface(const sw12::SingleRenderer& r) { return bool(r.chain); }
inline bool presented(const sw12::SingleRenderer& r) { return r.cadence.presented; }
inline void timing_reset(sw12::SingleRenderer& r) { r.timing.reset(); }
inline bool timing_valid(const sw12::SingleRenderer& r) { return r.timing && r.timing->valid; }
inline bool has_timing(const sw12::SingleRenderer& r) { return bool(r.timing); }
inline TimingCounters timing_counters(const sw12::SingleRenderer& r) {
    if (!r.timing) return {};
    return {r.timing->skipped, r.timing->rejected, r.timing->pending()};
}
inline void enable_timing(sw12::SingleRenderer& r) { r.enable_timing(); }
inline void reset_timing_counters(sw12::SingleRenderer& r) {
    if (!r.timing) return;
    r.timing->skipped = 0;
    r.timing->rejected = 0;
}
template <class F, class P>
inline void poll_timing(sw12::SingleRenderer& r, F f, P p) {
    if (r.timing) r.timing->poll(r.gpu, f, p);
}
template <class F>
inline void poll_timing(sw12::SingleRenderer& r, F f) {
    if (r.timing) r.timing->poll(r.gpu, f, [](auto&&...) {});
}
inline bool has_graph(const sw12::SingleRenderer& r) { return bool(r.graph); }
inline ID3D12Device5* device5(sw12::SingleRenderer& r) {
    ComPtr<ID3D12Device5> out;
    if (r.dev && SUCCEEDED(r.dev.As(&out))) return out.Get();
    return nullptr;
}
#endif
} // namespace swops

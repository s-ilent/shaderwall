#pragma once
// Backend-neutral operations on the renderer a controller drives.
//
// The two renderers keep their own graphics models and resource types. This header only names the
// narrow surface the host actually needs, so call sites stop reaching into backend-specific
// members. Selection is still compile time; nothing here chooses a backend.
// The host defines SW_D3D12_EXPERIMENT and the consumer products define SW_D3D12_CONSUMERS. Both
// mean the Direct3D 12 renderer is present, so the operations are compiled for either.
#if defined(SW_D3D12_EXPERIMENT) || defined(SW_D3D12_CONSUMERS)
#define SW_D3D12_OPS 1
#endif
#include "backend_pool.h"
#ifdef SW_D3D12_OPS
#include "d3d12_single.h"
#endif
#include "renderer.h"
#include "renderer_error.h"

struct ID3D12Device5;
#include <exception>
#include <iostream>
#include <memory>
#ifdef SW_D3D12_OPS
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
inline HANDLE ready(const Renderer& r) { return r.ready; }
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
#ifdef SW_D3D12_OPS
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
inline HANDLE ready(const sw12::SingleRenderer& r) { return r.ready; }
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

// --- Presentation reconfiguration ---
// The Direct3D 12 renderer also takes the target display description; the Direct3D 11 signature
// has no such parameter.
inline void reconfigure(Renderer& r, UINT w, UINT h, UINT ow, UINT oh, swcolor::SurfaceFormat format,
    const shader_source::Loaded* replacement, const swparam::Overrides* values, const swcolor::DisplayDescription*) {
    r.reconfigure(w, h, ow, oh, format, replacement, values);
}
#ifdef SW_D3D12_OPS
inline void reconfigure(sw12::SingleRenderer& r, UINT w, UINT h, UINT ow, UINT oh, swcolor::SurfaceFormat format,
    const shader_source::Loaded* replacement, const swparam::Overrides* values, const swcolor::DisplayDescription* display) {
    r.reconfigure(w, h, ow, oh, format, replacement, values, display);
}
#endif
// --- Hooks that only the Direct3D 12 shrink path needs ---
inline void shader_reset_hooks(Renderer&) {}
#ifdef SW_D3D12_OPS
inline void shader_reset_hooks(sw12::SingleRenderer& r) {
    // A new graph starts at frame zero; in-flight frame leases retain the previous timing heap.
    r.timing.reset();
    if (!r.adaptive) return;
    try {
        r.enable_timing();
    } catch (const std::exception& e) {
        std::cerr << "GPU timing allocation failed: " << e.what() << '\n';
    }
}
#endif
// --- Frame slot reservation ---
inline void collect_completed(Renderer&) {}
inline bool slot_ready(Renderer&) { return true; }
inline HANDLE slot_wait_handle(Renderer&) { return nullptr; }
inline HRESULT removal_reason(const Renderer& r) { return device_removed_reason(r); }
#ifdef SW_D3D12_OPS
inline void collect_completed(sw12::SingleRenderer& r) { r.collect_completed(); }
inline bool slot_ready(sw12::SingleRenderer& r) { return r.slot_ready(); }
inline HANDLE slot_wait_handle(sw12::SingleRenderer& r) { return r.slot_wait_handle(); }
inline HRESULT removal_reason(const sw12::SingleRenderer& r) {
    const auto removed = device_removed_reason(r);
    // A poisoned shared device reports removal even when the device object still answers.
    if (r.shared && r.shared->poisoned && SUCCEEDED(removed)) return DXGI_ERROR_DEVICE_REMOVED;
    return removed;
}
#endif


// --- Failure classification ---
inline bool recoverable_after_failure(const Renderer&, HRESULT reason) { return device_lost(reason); }
inline bool terminal_on_failure(const Renderer&, bool recovery, bool) { return !recovery; }
#ifdef SW_D3D12_OPS
inline bool recoverable_after_failure(const sw12::SingleRenderer& r, HRESULT reason) {
    return device_lost(reason) || (r.shared && r.shared->poisoned) || SUCCEEDED(reason);
}
inline bool terminal_on_failure(const sw12::SingleRenderer&, bool recovery, bool recoverable) {
    return !recovery || !recoverable;
}
#endif


// Validation-only fault injection. Only the Direct3D 12 renderer has a device interface to remove.
inline bool inject_removal(Renderer&) { return false; }
#ifdef SW_D3D12_OPS
inline bool inject_removal(sw12::SingleRenderer& r) {
    ComPtr<ID3D12Device5> device;
    if (!r.dev || FAILED(r.dev.As(&device))) return false;
    device->RemoveDevice();
    return true;
}
#endif
// --- Debug-layer flush ---
// Only the Direct3D 12 renderer owns a debug device with a message queue to drain, and only while
// its shared adapter device is still healthy.
inline void debug_verify(Renderer&) {}
#ifdef SW_D3D12_OPS
inline void debug_verify(sw12::SingleRenderer& r) {
    if (!r.shared || r.shared->poisoned) return;
    if (FAILED(r.shared->device->GetDeviceRemovedReason())) return;
    r.verify_debug();
}
#endif

// A frame slot is always available on Direct3D 11, which presents from the immediate context.
inline bool frame_ready(Renderer&) { return true; }
#ifdef SW_D3D12_OPS
inline bool frame_ready(sw12::SingleRenderer& r) { return r.frame_ready(); }
#endif
// Exercise-format diagnostics are only meaningful where transport selection exists.
inline std::string surface_diagnostics(Renderer&) { return {}; }
#ifdef SW_D3D12_OPS
inline std::string surface_diagnostics(sw12::SingleRenderer& r) { return r.surface_diagnostics(); }
#endif
// The presentation latch records a successful present so the static-shader cadence can sleep.
inline void presented_ok(Renderer& r) { r.cadence.presented_ok(); }
#ifdef SW_D3D12_OPS
inline void presented_ok(sw12::SingleRenderer& r) { r.cadence.presented_ok(); }
#endif

// Compile-time contract for the normalized surface. Taking the address of each operation with the
// compiled backend's renderer type fails the build if an overload for that backend goes missing,
// which is the failure mode a future edit is most likely to introduce.
inline void contract_check() {
    using R = swbackend::MultiRenderer;
    (void)static_cast<HRESULT (*)(const R&)>(&device_removed_reason);
    (void)static_cast<const swstatic::Latch& (*)(const R&)>(&cadence);
    (void)static_cast<UINT (*)(const R&)>(&width);
    (void)static_cast<UINT (*)(const R&)>(&height);
    (void)static_cast<swcolor::SurfaceFormat (*)(const R&)>(&surface);
    (void)static_cast<swcolor::SurfaceFormat (*)(const R&)>(&requested_surface);
    (void)static_cast<const LUID& (*)(const R&)>(&adapter_luid);
    (void)static_cast<bool (*)(const R&)>(&has_surface);
    (void)static_cast<bool (*)(const R&)>(&has_graph);
    (void)static_cast<bool (*)(const R&)>(&has_timing);
    (void)static_cast<TimingCounters (*)(const R&)>(&timing_counters);
    (void)static_cast<void (*)(R&)>(&timing_reset);
    (void)static_cast<void (*)(R&)>(&enable_timing);
    (void)static_cast<void (*)(R&)>(&reset_timing_counters);
    (void)static_cast<void (*)(R&)>(&shader_reset_hooks);
    (void)static_cast<void (*)(R&)>(&collect_completed);
    (void)static_cast<bool (*)(R&)>(&frame_ready);
    (void)static_cast<bool (*)(R&)>(&slot_ready);
    (void)static_cast<void (*)(R&)>(&debug_verify);
    (void)static_cast<void (*)(R&)>(&presented_ok);
    (void)static_cast<bool (*)(const R&)>(&presented);
    (void)static_cast<const DXGI_ADAPTER_DESC& (*)(const R&)>(&adapter_desc);
    (void)static_cast<std::string (*)(R&)>(&surface_diagnostics);
    (void)static_cast<bool (*)(R&)>(&inject_removal);
    (void)static_cast<HANDLE (*)(R&)>(&slot_wait_handle);
    (void)static_cast<void (*)(R&, UINT, UINT, UINT, UINT, swcolor::SurfaceFormat, const shader_source::Loaded*,
        const swparam::Overrides*, const swcolor::DisplayDescription*)>(&reconfigure);
}
// poll_timing is a template, so it cannot be addressed by the cast list above. These bodies are
// compiled, never called, and fail the build if the one-callback poll stops existing for a backend.
inline void contract_poll(Renderer* r) {
    if (r) poll_timing(*r, [](int, uint64_t, double) {});
}
#ifdef SW_D3D12_OPS
inline void contract_poll(sw12::SingleRenderer* r) {
    if (r) poll_timing(*r, [](int, uint64_t, double) {});
}
#endif
inline const bool contractChecked = (contract_check(), true);
} // namespace swops

#pragma once
// Runtime backend choice for the production executable. A thin variant over the two renderers that
// already exist; it forwards what the host uses and does not unify their graphics models. Only the
// single-output path uses it, so the multi-output controller and its pool are untouched.
#include "backend_pool.h"
#include "renderer_ops.h"
#include <memory>
#include <string>
#include <string_view>

namespace swbackend {
#ifdef SW_D3D12_EXPERIMENT
struct FallbackNote {
    bool occurred = false;
    Backend requested = Backend::D3D12;
    Backend effective = Backend::D3D12;
    std::string reason;
};

class RendererSession {
  public:
    explicit RendererSession(std::unique_ptr<Renderer> d3d11) : which(Backend::D3D11), d3d11(std::move(d3d11)) {}
    explicit RendererSession(std::unique_ptr<sw12::SingleRenderer> d3d12) : which(Backend::D3D12), d3d12(std::move(d3d12)) {}
    RendererSession(const RendererSession&) = delete;
    RendererSession& operator=(const RendererSession&) = delete;

    Backend backend() const { return which; }
    bool d3d12_path() const { return which == Backend::D3D12; }
    HANDLE ready() const { return d3d12_path() ? d3d12->ready : d3d11->ready; }
    const Renderer* d3d11_const() const { return d3d11.get(); }
    const sw12::SingleRenderer* d3d12_const() const { return d3d12.get(); }
    Renderer* d3d11_renderer() { return d3d11.get(); }
    sw12::SingleRenderer* d3d12_renderer() { return d3d12.get(); }
    double vram() const { return d3d12_path() ? d3d12->vram() : d3d11->vram(); }
    bool uses_cursor() const { return d3d12_path() ? d3d12->uses_cursor() : d3d11->uses_cursor(); }
    bool needs_frame(bool continuous = false) {
        return d3d12_path() ? d3d12->needs_frame(continuous) : d3d11->needs_frame(continuous);
    }
    bool presentation_changed(const swcolor::Presentation& t) const {
        return d3d12_path() ? d3d12->presentation_changed(t) : d3d11->presentation_changed(t);
    }
    bool apply_presentation(const swcolor::Presentation& t, UINT w, UINT h) {
        return d3d12_path() ? d3d12->apply_presentation(t, w, h) : d3d11->apply_presentation(t, w, h);
    }
    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {
        if (d3d12_path())
            d3d12->draw(data, phase, submit, present);
        else
            d3d11->draw(data, phase, submit, present);
    }
    void load(const fs::path& path, const swparam::Overrides& values = {}) {
        if (d3d12_path())
            d3d12->load(path, values);
        else
            d3d11->load(path, values);
    }
    void load_prepared(const shader_source::Loaded& shader, const swparam::Overrides& values = {}) {
        if (d3d12_path())
            d3d12->load_prepared(shader, values);
        else
            d3d11->load_prepared(shader, values);
    }
    void load_text(const std::string& source, const swparam::Overrides& values = {}, std::string_view prepared = {}) {
        if (d3d12_path())
            d3d12->load_text(source, values);
        else
            d3d11->load_text(source, values, prepared);
    }
    void set_cursor(swparam::Cursor value) {
        if (d3d12_path())
            d3d12->set_cursor(value);
        else
            d3d11->set_cursor(value);
    }
    void set_display(const swcolor::DisplayDescription& d) {
        if (d3d12_path())
            d3d12->set_display(d);
        else
            d3d11->set_display(d);
    }
    bool set_exposure(double ev) { return d3d12_path() ? d3d12->set_exposure(ev) : d3d11->set_exposure(ev); }
    bool set_parameters(const swparam::Overrides& v) {
        return d3d12_path() ? d3d12->set_parameters(v) : d3d11->set_parameters(v);
    }

  private:
    Backend which;
    std::unique_ptr<sw12::SingleRenderer> d3d12;
    std::unique_ptr<Renderer> d3d11;
};

using SingleOutputRenderer = RendererSession;
inline Backend backend_of(const RendererSession& s) { return s.backend(); }

// The preferred backend is tried first. A construction failure falls back to the other one and
// records why; a shader that fails to compile later is not this path.
inline std::unique_ptr<RendererSession> make_session(HWND hwnd, UINT width, UINT height, UINT outputW, UINT outputH,
    bool instrument, swcolor::SurfaceFormat format, const std::wstring& monitor, bool adaptive, bool debug,
    Backend preferred, FallbackNote& note) {
    note = {};
    note.requested = preferred;
    if (preferred == Backend::D3D12) {
        try {
            note.effective = Backend::D3D12;
            return std::make_unique<RendererSession>(make_d3d12(hwnd, width, height, outputW, outputH, instrument, format, monitor, adaptive, debug));
        } catch (const std::exception& e) {
            note.occurred = true;
            note.effective = Backend::D3D11;
            note.reason = e.what();
        }
    }
    return std::make_unique<RendererSession>(make_d3d11(hwnd, width, height, outputW, outputH, instrument, format, adaptive));
}
#else
// Only one backend is compiled in, so the host still selects through the same call. The preference
// for Direct3D 12 is answered by reporting that it is absent from this build.
using SingleOutputRenderer = Renderer;
inline Backend backend_of(const Renderer&) { return Backend::D3D11; }
struct FallbackNote {
    bool occurred = false;
    Backend requested = Backend::D3D12;
    Backend effective = Backend::D3D11;
    std::string reason;
};
inline std::unique_ptr<SingleOutputRenderer> make_session(HWND hwnd, UINT width, UINT height, UINT outputW,
    UINT outputH, bool instrument, swcolor::SurfaceFormat format, const std::wstring& monitor, bool adaptive,
    bool debug, Backend preferred, FallbackNote& note) {
    (void)monitor;
    (void)debug;
    note = {};
    note.requested = preferred;
    note.effective = Backend::D3D11;
    if (preferred == Backend::D3D12) {
        note.occurred = true;
        note.reason = "Direct3D 12 backend is not compiled into this build";
    }
    return make_d3d11(hwnd, width, height, outputW, outputH, instrument, format, adaptive);
}
#endif
} // namespace swbackend

namespace swops {
#ifdef SW_D3D12_EXPERIMENT
using RenderSession = swbackend::RendererSession;
inline HRESULT device_removed_reason(const RenderSession& s) { return s.d3d12_path() ? device_removed_reason(*s.d3d12_const()) : device_removed_reason(*s.d3d11_const()); }
inline auto cadence(const RenderSession& s) { return s.d3d12_path() ? swops::cadence(*s.d3d12_const()) : swops::cadence(*s.d3d11_const()); }
inline UINT width(const RenderSession& s) { return s.d3d12_path() ? width(*s.d3d12_const()) : width(*s.d3d11_const()); }
inline UINT height(const RenderSession& s) { return s.d3d12_path() ? height(*s.d3d12_const()) : height(*s.d3d11_const()); }
inline swcolor::SurfaceFormat surface(const RenderSession& s) { return s.d3d12_path() ? surface(*s.d3d12_const()) : surface(*s.d3d11_const()); }
inline swcolor::SurfaceFormat requested_surface(const RenderSession& s) { return s.d3d12_path() ? requested_surface(*s.d3d12_const()) : requested_surface(*s.d3d11_const()); }
inline const LUID& adapter_luid(const RenderSession& s) { return s.d3d12_path() ? adapter_luid(*s.d3d12_const()) : adapter_luid(*s.d3d11_const()); }
inline const DXGI_ADAPTER_DESC& adapter_desc(const RenderSession& s) { return s.d3d12_path() ? adapter_desc(*s.d3d12_const()) : adapter_desc(*s.d3d11_const()); }
inline bool has_graph(const RenderSession& s) { return s.d3d12_path() ? has_graph(*s.d3d12_const()) : has_graph(*s.d3d11_const()); }
inline HANDLE ready(const RenderSession& s) { return s.ready(); }
inline bool has_timing(const RenderSession& s) { return s.d3d12_path() ? has_timing(*s.d3d12_const()) : has_timing(*s.d3d11_const()); }
inline bool timing_valid(const RenderSession& s) { return s.d3d12_path() ? timing_valid(*s.d3d12_const()) : timing_valid(*s.d3d11_const()); }
inline TimingCounters timing_counters(const RenderSession& s) { return s.d3d12_path() ? timing_counters(*s.d3d12_const()) : timing_counters(*s.d3d11_const()); }
inline void timing_reset(RenderSession& s) {
    if (s.d3d12_path())
        timing_reset(*s.d3d12_renderer());
    else
        timing_reset(*s.d3d11_renderer());
}
inline void enable_timing(RenderSession& s) {
    if (s.d3d12_path())
        enable_timing(*s.d3d12_renderer());
    else
        enable_timing(*s.d3d11_renderer());
}
inline void reset_timing_counters(RenderSession& s) {
    if (s.d3d12_path())
        reset_timing_counters(*s.d3d12_renderer());
    else
        reset_timing_counters(*s.d3d11_renderer());
}
inline bool frame_ready(RenderSession& s) { return s.d3d12_path() ? frame_ready(*s.d3d12_renderer()) : frame_ready(*s.d3d11_renderer()); }
inline void debug_verify(RenderSession& s) {
    if (s.d3d12_path())
        debug_verify(*s.d3d12_renderer());
    else
        debug_verify(*s.d3d11_renderer());
}
inline std::string surface_diagnostics(RenderSession& s) { return s.d3d12_path() ? surface_diagnostics(*s.d3d12_renderer()) : surface_diagnostics(*s.d3d11_renderer()); }
inline bool inject_removal(RenderSession& s) { return s.d3d12_path() ? inject_removal(*s.d3d12_renderer()) : inject_removal(*s.d3d11_renderer()); }
inline bool recoverable_after_failure(const RenderSession& s, HRESULT reason) { return s.d3d12_path() ? recoverable_after_failure(*s.d3d12_const(), reason) : recoverable_after_failure(*s.d3d11_const(), reason); }
inline bool terminal_on_failure(const RenderSession& s, bool recovery, bool recoverable) { return s.d3d12_path() ? terminal_on_failure(*s.d3d12_const(), recovery, recoverable) : terminal_on_failure(*s.d3d11_const(), recovery, recoverable); }
template <class F>
inline void poll_timing(RenderSession& s, F f) {
    if (s.d3d12_path())
        poll_timing(*s.d3d12_renderer(), f);
    else
        poll_timing(*s.d3d11_renderer(), f);
}
template <class F, class P>
inline void poll_timing(RenderSession& s, F f, P p) {
    if (s.d3d12_path())
        poll_timing(*s.d3d12_renderer(), f, p);
    else
        poll_timing(*s.d3d11_renderer(), f, p);
}
#endif
} // namespace swops

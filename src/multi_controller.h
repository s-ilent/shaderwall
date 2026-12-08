#pragma once
#include "cli.h"
#include "console_output.h"
#include "backend_pool.h"
#include "batch_session.h"
#include "renderer_error.h"
#include "utf8_path.h"
#include <print>
#include "win_handle.h"
#include "defaults_config.h"
#include "playlist_runtime.h"
#include "playlist_asset.h"
#include "personalization_win.h"
#include "display_name_win.h"
#include "resolution_policy.h"
#include "session_log_win.h"
// Included after Renderer and the desktop helpers. All GPU work remains on one thread.
namespace swmulti_win {
static_assert(swmulti::maxOutputs == swdiag::maxOutputs, "Profile and diagnostic output limits must agree");
// swwin::Handle is the shared owner; the local struct was superseded by it.
using Handle = swwin::Handle;
struct SessionLease {
    Handle mutex;
    explicit SessionLease(bool acquire) : mutex(acquire ? CreateMutexW(nullptr, FALSE, L"Local\\ShaderWall.DesktopOwner") : nullptr) {
        if (acquire) {
            DWORD e = GetLastError();
            if (!mutex.h) throw std::runtime_error("Cannot create desktop ownership mutex");
            if (e == ERROR_ALREADY_EXISTS) throw std::runtime_error("ShaderWall desktop instance already running; exit it first");
        }
    }
};
inline bool requested(int argc, wchar_t** argv) {
    if (argc == 1) {
        std::error_code ec;
        return fs::is_regular_file(swsettings::default_path().parent_path() / L"multi.toml", ec);
    }
    return swcli::requests_multi(argc, argv);
}
inline fs::path default_profile() { return swsettings::default_path().parent_path() / L"multi.toml"; }
inline std::wstring startup_command() { return swmulti::startup_command((shader_source::executable_dir() / L"ShaderWallStartup.exe").wstring()); }
inline void startup(bool enable) {
    if (enable) {
        if (!fs::is_regular_file(shader_source::executable_dir() / L"ShaderWallStartup.exe")) throw std::runtime_error("Autostart launcher missing; run build.cmd");
        if (!fs::is_regular_file(default_profile())) throw std::runtime_error("Save default multi profile before enabling autostart");
        (void)swmulti::load(default_profile());
        swtray::set_startup(startup_command(), true);
    } else
        swtray::set_startup(L"", false);
}
inline bool same(const Monitor& a, const Monitor& b) { return a.name == b.name && a.id == b.id && a.primary == b.primary && EqualRect(&a.area, &b.area) && EqualRect(&a.work, &b.work); }
inline std::wstring widen(const std::string& s) { return swutf8::widen(s).wstring(); }
using swbackend::gpu_healthy;
using swbackend::multiDebug;
using swbackend::MultiGpu;
using swbackend::MultiRenderer;
using GpuKey = swbackend::GpuKey;
struct GpuPool {
    swbackend::Pool devices;
    std::shared_ptr<MultiGpu> get(const Monitor& m) {
        ComPtr<IDXGIFactory1> f;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&f)), "adapter enumeration factory");
        for (UINT a = 0;; ++a) {
            ComPtr<IDXGIAdapter1> adapter;
            auto hr = f->EnumAdapters1(a, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            check(hr, "adapter enumeration");
            for (UINT i = 0;; ++i) {
                ComPtr<IDXGIOutput> out;
                hr = adapter->EnumOutputs(i, &out);
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                check(hr, "output enumeration");
                DXGI_OUTPUT_DESC d{};
                check(out->GetDesc(&d), "output description");
                if (d.AttachedToDesktop && m.name == d.DeviceName) {
                    DXGI_ADAPTER_DESC1 info{};
                    check(adapter->GetDesc1(&info), "adapter description");
                    GpuKey key{info.AdapterLuid.HighPart, info.AdapterLuid.LowPart};
                    return devices.acquire(key, adapter.Get(), info);
                }
            }
        }
        throw std::runtime_error("No DXGI adapter for selected monitor");
    }
};
struct Output {
    std::wstring key, label, trayName;
    swsettings::Settings settings;
    fs::path path;
    std::optional<fs::path> pendingPath;
    struct SurfaceMode {
        double scale;
        bool hdr, highPrecisionSDR, packedHDR = false;
    };
    std::optional<SurfaceMode> pendingMode;
    std::optional<swparam::Overrides> pendingParameters;
    swresolution::Policy resolution;
    std::string switchStatus;
    std::string requestedShader;
    // Playback state for this output. A single-entry playlist is the fixed
    // wallpaper case, so the session always exists and there is no separate mode.
    std::unique_ptr<swplaylist::Session> playback;
    std::optional<uint64_t> playbackRequest;
    std::string requestedOccurrence;
    std::string playbackStatus;
    bool cyclingPaused = false;
    // Resolved payload of the occurrence currently on screen. Kept so a rejected
    // candidate can fall back without re-resolving last good content.
    std::string activeWallpaper;
    std::string activeOccurrence;
    std::optional<swplaylist::CivilMinute> boundaryMinute;
    std::optional<unsigned> boundaryDistance;
    // User presets are shared by every output, so the runtime owns one store and
    // hands each output the same pointer. Null means the store could not be read;
    // authored presets still work and user references report themselves.
    const swpersonal::Store* presetStore = nullptr;
    uint64_t diagnosticPresents = 0;
    bool automatic = false, manualPause = false, available = false, paused = true, reserved = false, forceReload = false, terminal = false, coveredNow = false;
    bool everAttached = false;
    swdiag::Aggregate diagGpu, diagInterval;
    Clock::time_point diagLast{};
    uint64_t diagFrom = 0;
    bool diagActive = false, diagAttempted = false;
    void reset_diagnostic() {
        diagGpu.clear();
        diagInterval.clear();
        diagLast = {};
        diagFrom = frame;
    }
    void diagnostic_lease(bool enabled) {
        if (enabled != diagActive) {
            diagActive = enabled;
            reset_diagnostic();
            diagAttempted = false;
        }
        if (!renderer) return;
        if (!enabled && !renderer->adaptive && !renderer->instrumented) swops::timing_reset(*renderer);
        if (enabled && !diagAttempted && !swops::has_timing(*renderer)) {
            diagAttempted = true;
            try {
                swops::enable_timing(*renderer);
            } catch (const std::exception&) { /* Optional diagnostics must not interrupt rendering. */
            }
        }
    }
    // A live budget toggle must also change ownership of the timestamp ring.
    // Reuse an active diagnostics ring; never allocate or release per frame.
    void sync_budget_timing() {
        if (!renderer || renderer->adaptive == budget.enabled()) return;
        renderer->adaptive = budget.enabled();
        if (renderer->adaptive) {
            if (!swops::has_timing(*renderer) || !swops::timing_valid(*renderer)) {
                try {
                    swops::enable_timing(*renderer);
                } catch (const std::exception& e) {
                    swops::timing_reset(*renderer);
                    std::cerr << "GPU budget timing allocation failed: " << e.what() << '\n';
                }
            }
            if (!swops::has_timing(*renderer) || !swops::timing_valid(*renderer))
                std::print(stderr, "{}: GPU budget enabled but timestamps unavailable\n", swcon::narrow(label));
            else
                std::print("{}: GPU budget timing enabled\n", swcon::narrow(label));
        } else {
            if (!diagActive && !renderer->instrumented) swops::timing_reset(*renderer);
            std::print("{}: GPU budget timing disabled\n", swcon::narrow(label));
        }
    }
    Monitor monitor{};
    Host host{};
    HWND hwnd = nullptr;
    std::unique_ptr<MultiRenderer> renderer;
    std::unique_ptr<shader_source::Loaded> lastGood;
    std::unique_ptr<swhdr::MonitorProbe> hdr;
    double adapterBudget = 0;
    double effective_fps() const noexcept { return swrefresh::effective(settings.fps, monitor.refreshHz); }
    double initial_budget() const noexcept { return adapterBudget > 0 ? (settings.gpuBudget > 0 ? std::min(adapterBudget, settings.gpuBudget) : adapterBudget) : settings.gpuBudget; }
    swperf::Budget budget;
    swrecovery::Retry retry;
    Clock::time_point attempt{}, attached{}, due{}, last{}, poll{}, hdrCheck{};
    Clock::duration period{};
    double animation = 0;
    uint32_t frame = 0;
    uint64_t intervalPresents = 0;
    std::error_code ec;
    fs::file_time_type stamp{};
    ~Output() { detach(); }
    void detach() {
        if (playback) {
            if (playbackRequest) {
                playback->cancel(*playbackRequest, Clock::now());
                playbackRequest.reset();
                pendingPath.reset();
                pendingMode.reset();
                pendingParameters.reset();
            }
            playback->suspend(Clock::now());
        }
        reset_diagnostic();
        diagAttempted = false;
        if (owned_window(hwnd)) ShowWindow(hwnd, SW_HIDE);
        renderer.reset();
        hdr.reset();
        if (owned_window(hwnd)) DestroyWindow(hwnd);
        hwnd = nullptr;
        reserved = false;
        paused = true;
    }
    void defer(Clock::time_point now, bool reset = false) {
        detach();
        if (reset) {
            retry = {};
            terminal = false;
        }
        attempt = now + std::chrono::milliseconds(retry.delay_ms());
    }
    void reload() {
        auto candidate = std::make_unique<shader_source::Loaded>(shader_source::prepare(path, stopEvent));
        if (renderer) renderer->load_prepared(*candidate, settings.parameters);
        lastGood = std::move(candidate);
        resolution.blocked = false;
        resolution.expensive = resolution.cheap = 0;
        reset_diagnostic();
        if (renderer && !renderer->adaptive) {
            swops::timing_reset(*renderer);
            diagAttempted = false;
        }
        budget.reset(effective_fps(), budget.limit > 0 ? budget.limit : initial_budget(), frame);
        period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / effective_fps()));
    }
    UINT width_at(double scale) const { return swresolution::pixels(static_cast<unsigned>(monitor.area.right - monitor.area.left), scale); }
    UINT height_at(double scale) const { return swresolution::pixels(static_cast<unsigned>(monitor.area.bottom - monitor.area.top), scale); }
    void reset_timing_after_surface(bool newSurface = true) {
        if (newSurface) reserved = false;
        diagAttempted = false;
        reset_diagnostic();
        budget.reset(effective_fps(), budget.limit > 0 ? budget.limit : initial_budget(), frame);
        period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / effective_fps()));
        last = due = Clock::now();
    }
    void switch_shader() {
        if (!pendingPath || !renderer) return;
        auto candidatePath = *pendingPath;
        pendingPath.reset();
        auto requestedValues = std::move(pendingParameters);
        pendingParameters.reset();
        if (requestedValues && !pendingMode && candidatePath == path && lastGood) {
            const bool changed = renderer->set_parameters(*requestedValues);
            settings.parameters = std::move(*requestedValues);
            settings.shader = std::move(requestedShader);
            if (changed) due = Clock::now();
            switchStatus = "Shader parameters applied";
            return;
        }
        auto mode = pendingMode.value_or(SurfaceMode{settings.scale, settings.hdr, settings.highPrecisionSDR, settings.packedHDR});
        pendingMode.reset();
        const bool pathChanged = candidatePath != path;
        auto values = requestedValues ? std::move(*requestedValues) : pathChanged ? swparam::Overrides{}
                                                                                  : settings.parameters;
        // A bare Output (tests, editor preview) has no probe; use neutral SDR.
        const auto target = hdr ? hdr->read_presentation(mode.hdr, mode.highPrecisionSDR, false, mode.packedHDR) : swcolor::select_presentation({}, false, false);
        const bool resized = swops::has_surface(*renderer) && (width_at(mode.scale) != swops::width(*renderer) || height_at(mode.scale) != swops::height(*renderer));
        const bool surfaceChanged = swops::has_surface(*renderer) && (resized || renderer->presentation_changed(target));
        std::unique_ptr<shader_source::Loaded> candidate;
        if (pathChanged || !lastGood) candidate = std::make_unique<shader_source::Loaded>(shader_source::prepare(candidatePath, stopEvent));
        const bool resetShader = bool(candidate) || (resized && swops::has_graph(*renderer));
        if (surfaceChanged) {
            swops::reconfigure(*renderer, width_at(mode.scale), height_at(mode.scale), static_cast<UINT>(monitor.area.right - monitor.area.left), static_cast<UINT>(monitor.area.bottom - monitor.area.top), target.format(), resetShader ? (candidate ? candidate.get() : lastGood.get()) : nullptr, &values, &target.display);
        } else if (candidate)
            renderer->load_prepared(*candidate, values);
        else
            renderer->set_parameters(values);
        if (candidate) lastGood = std::move(candidate);
        renderer->set_display(target.display);
        path = std::move(candidatePath);
        settings.shader = std::move(requestedShader);
        settings.parameters = std::move(values);
        settings.scale = mode.scale;
        settings.hdr = mode.hdr;
        settings.highPrecisionSDR = mode.highPrecisionSDR;
        settings.packedHDR = mode.packedHDR;
        stamp = fs::last_write_time(path, ec);
        forceReload = false;
        if (resetShader) {
            frame = 0;
            animation = 0;
            swops::shader_reset_hooks(*renderer);
        }
        if (!renderer->adaptive) swops::timing_reset(*renderer);
        resolution.reset(settings.scale, Clock::now());
        reset_timing_after_surface(surfaceChanged);
        switchStatus = resetShader && surfaceChanged ? "Applied (shader state reset)" : "Applied";
    }
    // The playlist needs the occurrence resolved before it can become a pending
    // switch, because resolution is what turns a reference into a path and a
    // parameter set. `lookup` and `schema_of` are supplied by the caller so this
    // method stays free of catalogue and Library policy.
    template <class Lookup, class SchemaOf>
    bool queue_occurrence(const swplaylist::Entry& entry, Lookup lookup, SchemaOf schema_of) {
        requestedOccurrence = entry.id;
        auto asset = lookup(entry.selection.wallpaper, settings.hdr);
        if (!asset) {
            playbackStatus = std::string("Cannot activate ") + entry.id + ": " + swplayruntime::describe(swplayruntime::Problem::AssetMissing);
            return false;
        }
        const auto& target = asset->payload;
        swplayruntime::ResolveInput in{entry, {}, nullptr};
        try {
            in.schema = schema_of(target);
        } catch (const std::exception&) {
            playbackStatus = std::string("Cannot activate ") + entry.id + ": " + swplayruntime::describe(swplayruntime::Problem::SchemaUnavailable);
            return false;
        }
        // User presets are shared across outputs and refreshed by the editor; the
        // caller owns the store, so a null store simply means no user presets.
        in.store = presetStore;
        auto same_asset = [&](std::string_view a, std::string_view b) {
            if (swselection::same_wallpaper(a, b)) return true;
            auto left = lookup(a, settings.hdr);
            auto right = lookup(b, settings.hdr);
            return left && right && swselection::same_wallpaper(left->identity, right->identity);
        };
        auto resolved = swplayruntime::resolve(in, asset->identity, target, same_asset);
        if (const auto* problem = std::get_if<swplayruntime::Problem>(&resolved)) {
            playbackStatus = std::string("Cannot activate ") + entry.id + ": " + swplayruntime::describe(*problem);
            return false;
        }
        const auto& appearance = std::get<swplayruntime::Appearance>(resolved);
        pendingPath = appearance.path;
        pendingParameters = appearance.parameters;
        // A playlist switch never changes the surface mode; that stays a display
        // setting, so the transaction keeps the current scale and presentation.
        pendingMode.reset();
        requestedShader = entry.selection.wallpaper;
        return true;
    }
    // Publish the next playlist request, if the output may switch right now. The
    // host owns eligibility (pause, lock, display state, edit lease) and passes it
    // in; this method never starts a thread or a timer of its own.
    template <class Lookup, class SchemaOf>
    void poll_playlist(Clock::time_point now, bool outputEligible, bool editing, Lookup lookup, SchemaOf schema_of) {
        if (!playback) return;
        if (!outputEligible || editing) playback->suspend(now);
        if (playbackRequest || pendingPath) return; // drain an existing transaction first
        auto request = playback->poll(now, swplayruntime::civil_now(), outputEligible, editing);
        if (!request) {
            if (outputEligible && !playback->eligible_count()) playbackStatus = "No eligible playlist entries; retaining current wallpaper";
            return;
        }
        if (!queue_occurrence(request->entry, lookup, schema_of)) {
            // A rejected candidate is quarantined by reporting the failure; the
            // session then offers the next eligible entry instead of repeating it.
            if (!playback->complete(request->token, false, now)) playback->cancel(request->token, now);
            return;
        }
        playbackRequest = request->token;
        playbackStatus = "Activating " + request->entry.id;
    }
    // Report the outcome of the queued switch. Success means the renderer actually
    // published the new content, which switch_shader() establishes.
    void settle_playlist(Clock::time_point now, bool published) {
        if (!playback || !playbackRequest) return;
        playback->complete(*playbackRequest, published, now);
        playbackRequest.reset();
        if (published) {
            activeWallpaper = settings.shader;
            activeOccurrence = requestedOccurrence;
            playbackStatus = "Active playlist entry: " + activeOccurrence;
        }
    }
    void adaptive_resize(double scale) {
        if (!renderer || swops::has_graph(*renderer) || !swops::has_surface(*renderer)) return;
        auto w = width_at(scale), h = height_at(scale);
        if (w == swops::width(*renderer) && h == swops::height(*renderer)) {
            resolution.changed(scale, Clock::now());
            return;
        }
        swops::reconfigure(*renderer, w, h, static_cast<UINT>(monitor.area.right - monitor.area.left), static_cast<UINT>(monitor.area.bottom - monitor.area.top), swops::requested_surface(*renderer), nullptr, nullptr, nullptr);
        resolution.changed(scale, Clock::now());
        const auto priorRate = budget.rate;
        reset_timing_after_surface();
        budget.rate = std::min(priorRate, budget.ceiling);
        period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / budget.rate));
    }
    void attach(HINSTANCE instance, GpuPool& pool) {
        hdr = std::make_unique<swhdr::MonitorProbe>(monitor.name);
        const auto target = hdr->read_presentation(settings.hdr, settings.highPrecisionSDR, false, settings.packedHDR);
        host = desktop();
        if (!host.parent) throw std::runtime_error("No safe desktop host available");
        int w = monitor.area.right - monitor.area.left, h = monitor.area.bottom - monitor.area.top;
        if (w <= 0 || h <= 0) throw std::runtime_error("Invalid monitor dimensions");
        hwnd = wallpaper_window(instance, host, monitor, false, w, h);
        renderer = std::make_unique<MultiRenderer>(hwnd, UINT(std::max(1., std::round(w * settings.scale))), UINT(std::max(1., std::round(h * settings.scale))), w, h, false, target.format(), pool.get(monitor), initial_budget() > 0);
        renderer->set_display(target.display);
        renderer->set_exposure(settings.exposureEV);
        if (!lastGood)
            reload();
        else
            renderer->load_prepared(*lastGood, settings.parameters);
        pump_messages();
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0 || locked || !displayOn || !valid_host(host, hwnd) || !safe_order(host, hwnd)) throw std::runtime_error("Attachment invalidated before show");
        if (host.raised) {
            if (!SetWindowPos(hwnd, host.icons, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW)) throw std::runtime_error("Cannot show below icons");
        } else
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        if (!safe_order(host, hwnd)) {
            ShowWindow(hwnd, SW_HIDE);
            throw std::runtime_error("Wallpaper is not below desktop icons");
        }
        attached = last = due = Clock::now();
        poll = attached + std::chrono::milliseconds(250);
        hdrCheck = attached + std::chrono::seconds(2);
        stamp = fs::last_write_time(path, ec);
        period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / effective_fps()));
        frame = 0;
        reset_diagnostic();
        diagAttempted = false;
        budget.reset(effective_fps(), initial_budget());
        animation = 0;
        resolution.reset(settings.scale, attached);
        paused = true;
        reserved = false;
        std::print("Attached {} ({}, {})\n", swcon::narrow(label), swcon::narrow(monitor.name), swcolor::hdr_surface(swops::surface(*renderer)) ? "HDR" : "SDR");
    }
    // A queued SDR request must also be actionable after the old HDR surface was
    // detached by an OS display change. No old visible frame exists in this case.
    void attach_requested(HINSTANCE instance, GpuPool& pool) {
        if (!pendingPath) {
            attach(instance, pool);
            return;
        }
        auto newPath = *pendingPath;
        auto requestedValues = std::move(pendingParameters);
        pendingParameters.reset();
        auto mode = pendingMode.value_or(SurfaceMode{settings.scale, settings.hdr, settings.highPrecisionSDR, settings.packedHDR});
        pendingPath.reset();
        pendingMode.reset();
        auto oldSettings = settings;
        auto oldPath = path;
        auto oldGood = std::move(lastGood);
        const bool replace = newPath != oldPath || !oldGood;
        try {
            if (replace) {
                lastGood = std::make_unique<shader_source::Loaded>(shader_source::prepare(newPath, stopEvent));
            } else
                lastGood = std::move(oldGood);
            settings.parameters = requestedValues ? std::move(*requestedValues) : replace ? swparam::Overrides{}
                                                                                          : settings.parameters;
            path = std::move(newPath);
            settings.shader = requestedShader;
            settings.scale = mode.scale;
            settings.hdr = mode.hdr;
            settings.highPrecisionSDR = mode.highPrecisionSDR;
            settings.packedHDR = mode.packedHDR;
            attach(instance, pool);
            switchStatus = "Applied during attachment";
        } catch (...) {
            if (!replace) oldGood = std::move(lastGood);
            lastGood = std::move(oldGood);
            settings = std::move(oldSettings);
            path = std::move(oldPath);
            switchStatus = "Output update failed during attachment; previous settings retained";
            throw;
        }
    }
};
struct Options {
    fs::path config;
    bool custom = false, noConfig = false, save = false, print = false, list = false, all = false, tray = true, quiet = false, continuous = false;
    int seconds = 0;
    std::wstring monitor;
    std::vector<std::pair<std::wstring, std::wstring>> overrides;
};
inline void override_settings(swsettings::Settings& s, const std::vector<std::pair<std::wstring, std::wstring>>& opts) {
    for (auto& v : opts) {
        if (v.first == L"--shader") {
            s.shader = swutf8::path(fs::absolute(v.second).lexically_normal());
            s.parameters.clear();
        } else if (v.first == L"--fps")
            s.fps = swcli::number(v.second);
        else if (v.first == L"--scale")
            s.scale = swcli::number(v.second);
        else if (v.first == L"--hdr" || v.first == L"--sdr")
            s.hdr = v.first == L"--hdr";
        else if (v.first == L"--high-precision-sdr" || v.first == L"--standard-sdr")
            s.highPrecisionSDR = v.first == L"--high-precision-sdr";
        else if (v.first == L"--packed-hdr" || v.first == L"--fp16-hdr")
            s.packedHDR = v.first == L"--packed-hdr";
        else if (v.first == L"--pause" || v.first == L"--no-pause")
            s.pause = v.first == L"--pause";
        else if (v.first == L"--gpu-budget")
            s.gpuBudget = swcli::number(v.second);
        else if (v.first == L"--pause-apps")
            s.pauseApps = swutf8::path(fs::path(v.second));
        else if (v.first == L"--pause-gpu" || v.first == L"--no-pause-gpu")
            s.pauseGpu = v.first == L"--pause-gpu";
        else if (v.first == L"--pause-fullscreen" || v.first == L"--no-pause-fullscreen")
            s.pauseFullscreen = v.first == L"--pause-fullscreen";
        else if (v.first == L"--recover" || v.first == L"--no-recovery")
            s.recovery = v.first == L"--recover";
    }
    swsettings::validate(s);
}
inline void describe(const std::vector<Monitor>& ds) {
    for (size_t i = 0; i < ds.size(); ++i) std::print("{}: {} {}x{}{}\n  device={}\n", i, swcon::narrow(ds[i].name), ds[i].area.right - ds[i].area.left, ds[i].area.bottom - ds[i].area.top, ds[i].primary ? " (primary)" : "", ds[i].id.empty() ? "(ambiguous/unavailable)" : swcon::narrow(ds[i].id));
}
struct Runtime {
    Handle stop, timer;
    HWND control = nullptr;
    HPOWERNOTIFY power = nullptr;
    BOOL session = FALSE;
    std::unique_ptr<swtray::Tray> tray;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    Runtime() : stop(CreateEventW(nullptr, TRUE, FALSE, nullptr)), timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    void init(bool withTray) {
        if (!stop.h) throw std::runtime_error("CreateEvent failed");
        stopEvent = stop.h;
        SetConsoleCtrlHandler(ctrl, TRUE);
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = instance;
        wc.lpszClassName = L"ShaderWallWindow";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&wc)) throw std::runtime_error("RegisterClass failed");
        control = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"ShaderWallControl", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
        if (!control) throw std::runtime_error("Control window failed");
        power = RegisterPowerSettingNotification(control, &displayState, DEVICE_NOTIFY_WINDOW_HANDLE);
        session = WTSRegisterSessionNotification(control, NOTIFY_FOR_THIS_SESSION);
        if (!power || !session) std::cerr << "Power/session notification registration incomplete\n";
        if (withTray) {
            tray = std::make_unique<swtray::Tray>(control);
            activeTray = tray.get();
            if (!tray->refresh()) std::cerr << "Tray unavailable; will retry\n";
        }
    }
    ~Runtime() {
        activeTray = nullptr;
        tray.reset();
        if (session) WTSUnRegisterSessionNotification(control);
        if (power) UnregisterPowerSettingNotification(power);
        if (control) DestroyWindow(control);
        SetConsoleCtrlHandler(ctrl, FALSE);
        stopEvent = nullptr;
    }
    void wait(std::vector<HANDLE>& handles, Clock::time_point until, std::vector<Output*>& owners, bool frameDeadline) {
        auto now = Clock::now();
        DWORD ms = wait_ms(until, now);
        bool high = false;
        if (frameDeadline && timer.h && until > now && until - now < std::chrono::milliseconds(250)) {
            LARGE_INTEGER t;
            t.QuadPart = -std::max<LONGLONG>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(until - now).count() / 100);
            if (SetWaitableTimer(timer.h, &t, 0, nullptr, nullptr, FALSE)) {
                handles.push_back(timer.h);
                high = true;
                ms = INFINITE;
            }
        }
        DWORD r = MsgWaitForMultipleObjectsEx(static_cast<DWORD>(handles.size()), handles.data(), ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (high) CancelWaitableTimer(timer.h);
        if (r == WAIT_FAILED) throw std::runtime_error("Multi-output wait failed");
        if (r > WAIT_OBJECT_0 && r < WAIT_OBJECT_0 + 1 + owners.size()) owners[r - WAIT_OBJECT_0 - 1]->reserved = true;
    }
};
inline int run(swmulti::Config config, const Options& opts) {
    const bool recoveryOverride = std::any_of(opts.overrides.begin(), opts.overrides.end(), [](const auto& v) { return v.first == L"--recover" || v.first == L"--no-recovery"; });
    auto normal_recovery = [](swmulti::Config& c) {
        c.defaults.recovery = true;
        for (auto& out : c.outputs) out.settings.recovery = true;
    };
    if (!recoveryOverride) normal_recovery(config);
    SessionLease lease(!opts.quiet);
    swperf::GamePause gamePause;
    gamePause.set_gpu_threshold(config.defaults.pauseGpuThreshold);
    gamePause.add(config.defaults.pauseFullscreen, config.defaults.pauseApps, config.defaults.pauseGpu);
    for (const auto& p : config.outputs) gamePause.add(p.settings.pauseFullscreen, p.settings.pauseApps, p.settings.pauseGpu);
    const bool liveEligible = !opts.noConfig && !opts.all && opts.monitor.empty() && opts.overrides.empty() && !opts.seconds;
    Handle profileChanged(liveEligible ? CreateEventW(nullptr, FALSE, FALSE, sweditor::event_name(opts.config).c_str()) : nullptr);
    std::unique_ptr<swdiag::Publisher> diagnostics;
    std::unique_ptr<swdiag::RequestLease> diagnosticLease;
    if (liveEligible) {
        diagnostics = std::make_unique<swdiag::Publisher>(opts.config);
        diagnosticLease = std::make_unique<swdiag::RequestLease>(opts.config);
    }
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const uint64_t diagnosticSession = (uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    Runtime rt;
    rt.init(opts.tray);
    GpuPool pool;
    std::vector<std::unique_ptr<Output>> outputs;
    bool allPaused = false;
    bool topologyError = false;
    auto started = Clock::now(), nextTopology = started, nextHost = started, nextTray = started, report = started, diagnosticAt = started, diagnosticLeasePoll = started;
    bool collect = false;
    unsigned totalPresents = 0;
    std::set<std::wstring> warned;
    const auto exeDir = shader_source::executable_dir();
    // One catalogue read per runtime. A rejected file degrades to the built-in
    // default for the whole session instead of failing every output.
    const auto shaderCatalog = swdefaults::load_optional(exeDir / L"defaults.toml");
    if (!shaderCatalog.warning.empty()) std::cerr << shaderCatalog.warning << '\n';
    const auto libraryRoot = swsettings::default_path().parent_path() / L"library";
    const auto presetPath = swpersonal::profile_store(opts.config, opts.custom);
    auto fallback_path = [&](bool hdr) {
        auto asset = swselection::resolve_asset(swselection::defaultWallpaper, libraryRoot, shaderCatalog.config, exeDir, hdr);
        return asset ? asset->payload : exeDir / L"shaders" / L"aurora.hlsl";
    };
    // One user preset store for the whole runtime. A rejected file degrades to
    // authored presets only, exactly as a rejected catalogue degrades to the
    // built-in default; neither stops the engine.
    swpersonal::Store presetStorage;
    std::optional<std::string> presetSnapshot;
    bool presetsLoaded = false;
    std::set<std::string> changedPresets;
    auto load_presets = [&] {
        changedPresets.clear();
        try {
            auto bytes = opts.noConfig ? std::optional<std::string>{} : swpersonal::snapshot(presetPath);
            if (presetsLoaded && bytes == presetSnapshot) return false;
            auto next = swpersonal::load(bytes);
            auto note = [&](const swpersonal::UserPreset& record, const swpersonal::Store& other) {
                const auto* old = swpersonal::find(other.presets, record.id);
                if (!old || !swselection::same_wallpaper(old->wallpaper, record.wallpaper) || !swparam::same_overrides(old->preset.values, record.preset.values))
                    changedPresets.insert(swidentity::guid_key(record.id));
            };
            for (const auto& record : next.presets) note(record, presetStorage);
            for (const auto& record : presetStorage.presets) note(record, next);
            presetStorage = std::move(next);
            presetSnapshot = std::move(bytes);
            presetsLoaded = true;
            return true;
        } catch (const std::exception& e) {
            // Keep the last accepted snapshot, but report the rejected source.
            std::cerr << "User presets unavailable: " << e.what() << '\n';
            return false;
        }
    };
    (void)load_presets();
    // The wallpaper reference to payload path mapping. Adopted Library entries and
    // bundled ids resolve through the same catalogue the profile already uses, so
    // there is one asset resolution path rather than a second one for playlists.
    auto lookup_wallpaper = [&](std::string_view reference, bool hdr) {
        return swselection::resolve_asset(reference, libraryRoot, shaderCatalog.config, exeDir, hdr);
    };
    auto schema_of = [&](const fs::path& payload) {
        return swparam::file_schema(payload);
    };
    // At most one stop event, one readiness handle per output and one timer.
    // Reuse the lists rather than allocating on every scheduler wake.
    std::vector<HANDLE> handles;
    std::vector<Output*> owners;
    handles.reserve(swmulti::maxOutputs + 2);
    owners.reserve(swmulti::maxOutputs);
    // Counters exist for both backends so the report below needs no backend branch. Only the
    // Direct3D 12 build can form a batch, so the switch and the pending storage stay guarded.
    const bool batchEnabled = swbatch::enabled();
    swbatch::Counters batch;
    struct PendingBatch {
        Output* output = nullptr;
        swbatch::Item item;
        Clock::time_point at{};
    };
    std::array<PendingBatch, swmulti::maxOutputs> pendingBatch{};
    auto add = [&](const std::wstring& key, const std::wstring& label, swsettings::Settings settings, bool automatic, const swplaylist::Playlist& playlist) {
        auto p = std::make_unique<Output>();
        p->key = key;
        p->label = label;
        p->adapterBudget = config.adapterBudget;
        p->path = fallback_path(settings.hdr);
        settings.shader.clear();
        settings.parameters.clear();
        p->settings = std::move(settings);
        p->automatic = automatic;
        p->attempt = Clock::now();
        p->presetStore = presetsLoaded ? &presetStorage : nullptr;
        // A seed per output keeps shuffle order independent across displays while
        // remaining reproducible for a given display in a given run.
        const auto seed = static_cast<unsigned>(outputs.size() + 1) * 2654435761u;
        p->playback = std::make_unique<swplaylist::Session>(playlist, seed);
        p->playbackStatus = "Waiting for playlist selection";
        outputs.push_back(std::move(p));
    };
    for (auto& p : config.outputs) add(widen(p.settings.monitor), widen(p.name), p.settings, false, p.playlist);
    auto reconcile = [&](const std::vector<Monitor>& ds, Clock::time_point now) {
        // Pinned and automatic profiles must never attach to the same output.
        std::set<int> claimed;
        for (auto& p : outputs)
            if (!p->automatic) {
                int n = select_monitor(ds, p->key);
                if (n >= 0 && !claimed.insert(n).second) throw std::runtime_error("Two profiles resolve to the same monitor");
            }
        if (config.all) {
            for (size_t i = 0; i < ds.size(); ++i) {
                const auto& m = ds[i];
                if (claimed.count(static_cast<int>(i))) continue;
                if (m.id.empty() || select_monitor(ds, m.id) != static_cast<int>(i)) {
                    if (warned.insert(m.name).second) std::print(stderr, "Skipping ambiguous monitor {}\n", swcon::narrow(m.name));
                    continue;
                }
                bool found = std::any_of(outputs.begin(), outputs.end(), [&](const auto& p) { return CompareStringOrdinal(p->key.c_str(), -1, m.id.c_str(), -1, TRUE) == CSTR_EQUAL; });
                if (!found) {
                    if (outputs.size() >= swmulti::maxOutputs) {
                        if (warned.insert(m.name).second) std::print(stderr, "Monitor profile capacity reached; skipping {}\n", swcon::narrow(m.name));
                        continue;
                    }
                    auto settings = config.defaults;
                    settings.monitor = swutf8::path(fs::path(m.id));
                    add(m.id, m.name, settings, true, config.defaultPlaylist);
                }
            }
        }
        for (auto& p : outputs) {
            int n = select_monitor(ds, p->key);
            bool available = n >= 0;
            if (!available) {
                if (p->available) {
                    p->available = false;
                    p->defer(now, false);
                    if (!p->settings.recovery) p->terminal = true;
                    std::print("Unavailable {}\n", swcon::narrow(p->label));
                }
                continue;
            }
            auto& m = ds[static_cast<size_t>(n)];
            if (!p->available || !same(m, p->monitor)) {
                bool reconnected = !p->available;
                bool wasAttached = p->renderer != nullptr;
                p->monitor = m;
                if (rt.tray) p->trayName = swdisplay::name(m.name);
                p->available = true;
                p->defer(now, reconnected && p->settings.recovery);
                if (wasAttached && !p->settings.recovery) p->terminal = true;
                p->attempt = now;
            } else if (p->monitor.refreshHz != m.refreshHz) {
                p->monitor.refreshHz = m.refreshHz;
                p->resolution.expensive = p->resolution.cheap = 0;
                if (p->budget.recap(p->effective_fps())) {
                    p->period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / p->budget.rate));
                    p->due = std::max(now, p->last + p->period);
                }
            }
        }
        // Retain disconnected outputs and their last known-good shaders for reconnection.
    };
    auto update_tray = [&]() {
        if (!rt.tray) return;
        rt.tray->items.clear();
        rt.tray->canRetry = false;
        for (const auto& p : outputs) {
            auto label = p->trayName.empty() ? p->label : p->trayName;
            if (!p->renderer) {
                label += L" (unavailable)";
                rt.tray->canRetry = true;
            }
            const bool canCycle = p->playback && p->playback->item_count() > 1;
            rt.tray->items.push_back({std::move(label), p->manualPause, canCycle,
                canCycle && p->playback->can_next(), canCycle && p->playback->can_previous(), p->cyclingPaused});
        }
        rt.tray->allPaused = allPaused;
        // Rotation controls appear only where rotation is possible: a display with
        // two or more entries, ignoring a disconnected one whose renderer is gone.
        rt.tray->canCycle = std::any_of(outputs.begin(), outputs.end(), [](const auto& p) {
            return p->playback && p->renderer && p->playback->item_count() > 1;
        });
        rt.tray->cyclingPaused = !outputs.empty() && std::all_of(outputs.begin(), outputs.end(), [](const auto& p) { return p->cyclingPaused; });
        // Optional UI affordances must not terminate the resident engine when
        // a file is inaccessible or disappears.
        rt.tray->canEdit = !opts.noConfig && swfile::regular_file(exeDir / L"ShaderWallSettings.exe");
        rt.tray->canStartup = !opts.custom && !opts.noConfig && swfile::regular_file(opts.config);
        try {
            rt.tray->startupEnabled = !swtray::registered_command().empty();
        } catch (...) {
            rt.tray->canStartup = false;
        }
    };
    auto observedPowerEpoch = playbackPowerEpoch;
    while (WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
        pump_messages();
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) break;
        auto now = Clock::now();
        if (observedPowerEpoch != playbackPowerEpoch) {
            observedPowerEpoch = playbackPowerEpoch;
            for (auto& p : outputs)
                if (p->playback) p->playback->suspend(now);
        }
        if (opts.seconds && now - started >= std::chrono::seconds(opts.seconds)) break;
        if (rt.tray && rt.tray->action) {
            auto action = std::exchange(rt.tray->action, 0u);
            if (action == swtray::quit) break;
            if (action == swtray::pause_all)
                allPaused = !allPaused;
            else if (action == swtray::pause_cycling) {
                // A global rotation pause: automatic selection stops everywhere,
                // while rendering and manual stepping continue.
                const bool pause = !std::all_of(outputs.begin(), outputs.end(), [](const auto& p) { return p->cyclingPaused; });
                for (auto& p : outputs) {
                    if (p->playback) p->playback->set_paused(pause, now);
                    p->cyclingPaused = pause;
                }
            } else if (action == swtray::next || action == swtray::previous) {
                // Manual stepping ignores the rotation pause, as required; it still
                // respects suspension through the ordinary switch gating, so nothing
                // is published while rendering is held.
                for (auto& p : outputs) {
                    if (!p->playback) continue;
                    if (action == swtray::next)
                        p->playback->next();
                    else
                        p->playback->previous();
                }
            } else if (action == swtray::reload) {
                (void)load_presets();
                for (auto& p : outputs) {
                    p->forceReload = true;
                    p->presetStore = presetsLoaded ? &presetStorage : nullptr;
                    if (p->playback) p->playback->refresh_assets(now, true);
                }
            } else if (action == swtray::retry) {
                for (auto& p : outputs)
                    if (!p->renderer) {
                        p->retry = {};
                        p->terminal = false;
                        p->attempt = now;
                    }
            } else if (action >= swtray::first_playlist && (action - swtray::first_playlist) / swtray::playlist_stride < outputs.size()) {
                const auto command = action - swtray::first_playlist;
                auto& p = outputs[command / swtray::playlist_stride];
                if (p->playback) {
                    switch (command % swtray::playlist_stride) {
                    case 0: p->playback->previous(); break;
                    case 1: p->playback->next(); break;
                    case 2:
                        p->cyclingPaused = !p->cyclingPaused;
                        p->playback->set_paused(p->cyclingPaused, now);
                        break;
                    }
                }
            } else if (action >= swtray::first_monitor && action - swtray::first_monitor < outputs.size()) {
                auto& p = outputs[action - swtray::first_monitor];
                p->manualPause = !p->manualPause;
            } else if (action == swtray::edit && rt.tray->canEdit) {
                try {
                    if (!sweditor::activate_settings(opts.config, false)) {
                        const auto editor = exeDir / L"ShaderWallSettings.exe";
                        const auto arg = opts.custom ? std::wstring(L"--config ") + shader_source::quote(opts.config.wstring()) : std::wstring{};
                        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", editor.c_str(), arg.c_str(), nullptr, SW_SHOWNORMAL)) <= 32) std::cerr << "Cannot open settings\n";
                    }
                } catch (const std::exception& e) {
                    std::cerr << e.what() << '\n';
                }
            } else if (action == swtray::startup && rt.tray->canStartup) {
                try {
                    startup(swtray::registered_command().empty());
                } catch (const std::exception& e) {
                    std::cerr << e.what() << '\n';
                }
            }
            update_tray();
        }
        if (profileChanged.h && WaitForSingleObject(profileChanged.h, 0) == WAIT_OBJECT_0) {
            try {
                const bool storeChanged = load_presets();
                for (auto& p : outputs) {
                    p->presetStore = presetsLoaded ? &presetStorage : nullptr;
                    if (storeChanged && p->playback) p->playback->refresh_presets(changedPresets, now);
                }
                auto next = swmulti::load(opts.config);
                normal_recovery(next);
                if (!sweditor::live_compatible(config, next)) {
                    std::cout << "Profile saved; restart required for structural settings changes\n";
                    for (auto& p : outputs) {
                        if (p->playbackRequest) {
                            p->playback->cancel(*p->playbackRequest, now);
                            p->playbackRequest.reset();
                        }
                        p->pendingPath.reset();
                        p->pendingMode.reset();
                        p->pendingParameters.reset();
                        p->switchStatus = "Profile requires restart";
                    }
                } else {
                    std::vector<const swsettings::Settings*> targets;
                    std::vector<const swplaylist::Playlist*> playlists;
                    targets.reserve(outputs.size());
                    playlists.reserve(outputs.size());
                    for (auto& p : outputs) {
                        const auto* target = &next.defaults;
                        const auto* playlist = &next.defaultPlaylist;
                        if (!p->automatic) {
                            auto index = sweditor::find(next, swutf8::path(fs::path(p->key)));
                            if (index < 0) throw std::runtime_error("Live profile identity mismatch");
                            const auto& profile = next.outputs[static_cast<size_t>(index)];
                            target = &profile.settings;
                            playlist = &profile.playlist;
                        }
                        targets.push_back(target);
                        playlists.push_back(playlist);
                    }

                    for (size_t i = 0; i < outputs.size(); ++i) {
                        auto& p = outputs[i];
                        auto* target = targets[i];
                        if (p->playbackRequest) {
                            p->playback->cancel(*p->playbackRequest, now);
                            p->playbackRequest.reset();
                        }
                        p->pendingPath.reset();
                        p->pendingMode.reset();
                        p->pendingParameters.reset();
                        p->playback->configure(*playlists[i], now);
                        p->boundaryMinute.reset();
                        if (p->settings.hdr != target->hdr) p->playback->refresh_default(now);
                        const bool modeChanged = p->settings.scale != target->scale || p->settings.hdr != target->hdr || p->settings.highPrecisionSDR != target->highPrecisionSDR || p->settings.packedHDR != target->packedHDR;
                        const bool restoreScale = (!target->adaptiveResolution || (target->gpuBudget <= 0 && next.adapterBudget <= 0)) && p->renderer && p->resolution.current != target->scale;
                        if (modeChanged || restoreScale) {
                            if (!p->renderer && !p->lastGood) {
                                p->settings.scale = target->scale;
                                p->settings.hdr = target->hdr;
                                p->settings.highPrecisionSDR = target->highPrecisionSDR;
                                p->settings.packedHDR = target->packedHDR;
                                p->path = fallback_path(target->hdr);
                            } else {
                                p->pendingPath = p->path;
                                p->pendingMode = Output::SurfaceMode{target->scale, target->hdr, target->highPrecisionSDR, target->packedHDR};
                                p->pendingParameters = p->settings.parameters;
                                p->requestedShader = p->settings.shader;
                            }
                        }
                        if (!p->renderer) {
                            p->terminal = false;
                            p->retry = {};
                            p->attempt = now;
                        }
                        p->switchStatus = "Profile settings accepted";
                        if (p->settings.adaptiveResolution != target->adaptiveResolution) {
                            p->resolution.blocked = false;
                            p->resolution.expensive = p->resolution.cheap = 0;
                        }
                        p->settings.adaptiveResolution = target->adaptiveResolution;
                        const bool cadenceChanged = p->settings.fps != target->fps || p->settings.gpuBudget != target->gpuBudget;
                        p->settings.fps = target->fps;
                        p->settings.gpuBudget = target->gpuBudget;
                        if (p->settings.exposureEV != target->exposureEV) {
                            p->settings.exposureEV = target->exposureEV;
                            if (p->renderer && p->renderer->set_exposure(target->exposureEV)) p->due = now;
                        }
                        p->settings.cursorInput = target->cursorInput;
                        p->settings.pause = target->pause;
                        p->settings.recovery = target->recovery;
                        if (cadenceChanged) {
                            p->resolution.expensive = p->resolution.cheap = 0;
                            p->budget.reset(p->effective_fps(), p->initial_budget(), p->frame);
                            p->period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / p->effective_fps()));
                            p->due = std::max(now, p->last + p->period);
                        }
                    }
                    config = std::move(next);
                    std::cout << "Accepted live profile settings; shader changes queued\n";
                }
            } catch (const std::exception& e) {
                std::cerr << "Live profile rejected: " << e.what() << '\n';
            }
        }
        if (changed || displayChanged || now >= nextTopology) {
            changed = displayChanged = false;
            nextTopology = now + std::chrono::seconds(2);
            // A failed enumeration is not a disconnected desktop. Keep the
            // last complete topology and retry on the next normal poll.
            std::optional<std::vector<Monitor>> inventory;
            try {
                inventory = monitors();
            } catch (const MonitorEnumerationError& e) {
                if (!topologyError) std::cerr << e.what() << "; retaining previous display inventory\n";
                topologyError = true;
            }
            if (inventory) {
                topologyError = false;
                reconcile(*inventory, now);
                update_tray();
            }
        }
        if (now >= nextTray) {
            nextTray = now + std::chrono::seconds(2);
            if (rt.tray && !rt.tray->refresh()) rt.tray->dirty = true;
            update_tray();
        }
        unsigned globalReasons = gamePause.reasons(now);
        bool global = globalReasons != 0 || systemSuspended;
        if (diagnosticLease && now >= diagnosticLeasePoll) {
            collect = diagnosticLease->active();
            diagnosticLeasePoll = now + std::chrono::milliseconds(250);
        }
        // Divide the optional per-adapter target across active animated outputs.
        // Static surfaces, paused/unavailable displays and other adapters do not consume shares.
        if (config.adapterBudget > 0 && !global && !allPaused && !locked && displayOn) {
            std::map<GpuKey, std::vector<Output*>> groups;
            for (auto& p : outputs)
                if (p->available && p->renderer && !p->manualPause) {
                    p->coveredNow = p->settings.pause && swocclusion::covered(p->hwnd, p->monitor.work);
                    if (!p->coveredNow && (!swops::cadence(*p->renderer).renderOnce || opts.continuous)) {
                        const auto& id = swops::adapter_luid(*p->renderer);
                        groups[{id.HighPart, id.LowPart}].push_back(p.get());
                    }
                }
            for (auto& group : groups) {
                std::vector<double> local;
                for (auto* p : group.second) local.push_back(p->settings.gpuBudget);
                auto shares = swperf::share_budget(config.adapterBudget, local);
                for (size_t i = 0; i < shares.size(); ++i) {
                    auto* p = group.second[i];
                    if (p->budget.limit != shares[i]) std::print("{}: adapter share {} ms/s\n", swcon::narrow(p->label), shares[i]);
                    if (p->budget.retarget(shares[i])) {
                        p->period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / p->budget.rate));
                        p->due = std::max(now, p->last + p->period);
                    }
                }
            }
        }
        bool inspect = now >= nextHost;
        if (inspect) nextHost = now + std::chrono::milliseconds(250);
        auto wake = std::min({nextTopology, nextHost, nextTray, now + std::chrono::milliseconds(250)});
        if (opts.seconds) wake = std::min(wake, started + std::chrono::seconds(opts.seconds));
        handles.clear();
        handles.push_back(stopEvent);
        owners.clear();
        auto nextFrame = Clock::time_point::max();
        auto frame_wake = [&](Clock::time_point due) {nextFrame=std::min(nextFrame,due);wake=std::min(wake,due); };
        swparam::PointerCycle pointerCycle;
        auto finish_draw = [&](Output& p, Clock::time_point at) {
            if (collect) {
                if (p.diagLast != Clock::time_point{}) p.diagInterval.add(std::chrono::duration<double, std::milli>(at - p.diagLast).count());
                p.diagLast = at;
            }
            ++p.frame;
            ++p.intervalPresents;
            ++p.diagnosticPresents;
            ++totalPresents;
            p.due = next_frame(p.due, Clock::now(), p.period);
            if (p.renderer->needs_frame(opts.continuous)) frame_wake(p.due);
        };
        std::size_t pendingCount = 0;
        auto batch_failed = [&](Output& p, const std::exception& e) {
            const auto reason = swops::device_removed_reason(*p.renderer);
            const auto* hr = dynamic_cast<const HrError*>(&e);
            bool recoverable = (hr && device_lost(hr->code)) || swops::recoverable_after_failure(*p.renderer, reason);
            if (FAILED(reason) && !device_lost(reason)) recoverable = false;
            // Decide terminality while the renderer still exists: defer() detaches
            // and resets it, so evaluating this afterwards would dereference a null.
            const bool terminal = swops::terminal_on_failure(*p.renderer, p.settings.recovery, recoverable);
            std::cerr << e.what() << '\n';
            p.defer(Clock::now());
            if (terminal) p.terminal = true;
        };
        auto submit_single = [&](const PendingBatch& job) {
            auto& p = *job.output;
            try {
                p.renderer->draw(job.item.data, job.item.phase);
                finish_draw(p, job.at);
            } catch (const std::exception& e) {
                batch_failed(p, e);
            }
        };
        for (auto& p : outputs) {
            if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) break;
            now = Clock::now();
            if (!collect && p->diagActive) p->diagnostic_lease(false);
            if (!p->available) continue;
            if (p->renderer && inspect) {
                p->retry.healthy(now - p->attached);
                // Once attached, a screen is no longer in a failing streak.
                p->terminal = false;
                HRESULT removed = swops::removal_reason(*p->renderer);
                bool invalid = !valid_host(p->host, p->hwnd) || !safe_order(p->host, p->hwnd);
                if (FAILED(removed) || invalid) {
                    p->defer(now);
                    if (!p->settings.recovery || (FAILED(removed) && !device_lost(removed))) p->terminal = true;
                }
            }
            if (p->renderer && p->hdr && displayOn && !locked && now >= p->hdrCheck) {
                p->hdrCheck = now + std::chrono::seconds(2);
                try {
                    const auto target = p->hdr->read_presentation(p->settings.hdr, p->settings.highPrecisionSDR, false, p->settings.packedHDR);
                    if (p->renderer->apply_presentation(target, static_cast<UINT>(p->monitor.area.right - p->monitor.area.left), static_cast<UINT>(p->monitor.area.bottom - p->monitor.area.top))) {
                        p->reset_timing_after_surface();
                        std::print("{}: presentation changed to {}\n", swcon::narrow(p->label), swcolor::hdr_surface(swops::surface(*p->renderer)) ? "HDR" : "SDR");
                    }
                } catch (const std::exception& e) {
                    std::cerr << e.what() << '\n';
                    p->defer(now);
                    if (!p->settings.recovery) p->terminal = true;
                }
            }
            if (!p->renderer) {
                if (p->playback) p->playback->suspend(now);
                // The first attach happens even during a global pause: a widget with no
                // frame must exist so it can draw the one frame it is owed.
                if (!p->terminal && displayOn && !locked &&
                    ((!allPaused && !p->manualPause && !global) || !p->everAttached)) {
                    if (now >= p->attempt) {
                        p->retry.attempted();
                        try {
                            if (!p->lastGood && !global && !allPaused && !p->manualPause)
                                p->poll_playlist(now, true, false, lookup_wallpaper, schema_of);
                            try {
                                p->attach_requested(rt.instance, pool);
                            } catch (const std::exception& e) {
                                if (!p->playbackRequest || p->renderer || dynamic_cast<const HrError*>(&e)) throw;
                                p->playbackStatus = std::string("Playlist activation failed: ") + e.what();
                                p->settle_playlist(Clock::now(), false);
                                p->attach_requested(rt.instance, pool);
                            }
                            if (p->playbackRequest) p->settle_playlist(Clock::now(), true);
                            p->everAttached = true;
                            p->retry.recovered();
                            p->terminal = false;
                        } catch (const std::exception& e) {
                            std::print(stderr, "{}: {}\n", swcon::narrow(p->label), e.what());
                            p->defer(Clock::now());
                            if (!p->settings.recovery) p->terminal = true;
                        }
                        update_tray();
                    }
                    if (!p->renderer) wake = std::min(wake, p->attempt);
                }
                continue;
            }
            // Selection changes follow the same gating as any other switch: a
            // suspended or occluded output keeps its last good frame and does not
            // advance the playlist, and an edit lease holds selection changes for
            // this output only.
            const bool covered = p->settings.pause && (config.adapterBudget > 0 ? p->coveredNow : swocclusion::covered(p->hwnd, p->monitor.work));
            const bool eligible = !global && !locked && displayOn && !allPaused && !p->manualPause && !covered;
            p->poll_playlist(Clock::now(), eligible, false, lookup_wallpaper, schema_of);
            if (p->pendingPath && eligible) {
                const bool playlistSwitch = p->playbackRequest.has_value();
                try {
                    p->switch_shader();
                    std::print("Switched wallpaper {}\n", swcon::narrow(p->label));
                    // A successful switch is the publication event the playlist
                    // waits for; acknowledging before this point would let a
                    // rejected candidate count as a committed selection.
                    if (playlistSwitch) p->settle_playlist(Clock::now(), true);
                } catch (const MultiRenderer::CompositionLost& e) {
                    p->switchStatus = e.what();
                    // Composition loss is not an asset failure: the candidate is
                    // neither published nor quarantined, so the request is
                    // cancelled and the occurrence remains eligible.
                    if (playlistSwitch) {
                        if (p->playback && p->playbackRequest) p->playback->cancel(*p->playbackRequest, Clock::now());
                        p->playbackRequest.reset();
                    }
                    p->defer(Clock::now());
                    continue;
                } catch (const std::exception& e) {
                    p->switchStatus = std::string("Switch failed; previous shader retained: ") + e.what() + " | Requested shader setting: " + p->requestedShader;
                    std::cerr << p->switchStatus << '\n';
                    const auto* hr = dynamic_cast<const HrError*>(&e);
                    const auto reason = swops::device_removed_reason(*p->renderer);
                    if ((hr && device_lost(hr->code)) || swops::recoverable_after_failure(*p->renderer, reason)) {
                        p->defer(Clock::now());
                        continue;
                    }
                    if (playlistSwitch) {
                        p->playbackStatus = p->switchStatus;
                        p->settle_playlist(Clock::now(), false);
                    }
                    p->last = p->due = Clock::now();
                }
            }
            if (!global && (p->forceReload || now >= p->poll)) {
                p->poll = now + std::chrono::milliseconds(250);
                auto stamp = fs::last_write_time(p->path, p->ec);
                if (p->forceReload || (!p->ec && stamp != p->stamp)) {
                    p->forceReload = false;
                    p->stamp = stamp;
                    try {
                        p->reload();
                        std::print("Reloaded {}\n", swcon::narrow(p->label));
                    } catch (const std::exception& e) {
                        std::cerr << e.what() << " (previous shader retained)\n";
                    }
                    p->last = p->due = Clock::now();
                }
                wake = std::min(wake, p->poll);
            }
            swops::collect_completed(*p->renderer);
            p->sync_budget_timing();
            now = Clock::now();
            if (p->playback && eligible) {
                if (auto deadline = p->playback->deadline()) wake = std::min(wake, *deadline);
                SYSTEMTIME local{};
                GetLocalTime(&local);
                const auto civil = swplayruntime::civil_now(local);
                if (!p->boundaryMinute || !swplaylist::same(*p->boundaryMinute, civil)) {
                    p->boundaryMinute = civil;
                    p->boundaryDistance = p->playback->boundary(civil);
                }
                if (p->boundaryDistance) {
                    const auto delta = std::chrono::minutes(*p->boundaryDistance) - std::chrono::seconds(local.wSecond) - std::chrono::milliseconds(local.wMilliseconds);
                    wake = std::min(wake, now + std::chrono::duration_cast<Clock::duration>(delta));
                }
            }
            bool pause = !eligible;
            if (pause != p->paused) {
                p->paused = pause;
                p->last = p->due = now;
            }
            // A widget with no frame yet draws one even while paused, so a workload,
            // occlusion or lock pause never leaves the desktop showing nothing.
            const bool firstFrame = !swops::presented(*p->renderer);
            if ((pause && !firstFrame) || !p->renderer->needs_frame(opts.continuous)) {
                p->diagLast = {};
                continue;
            }
            if (collect && (!swops::cadence(*p->renderer).renderOnce || opts.continuous)) p->diagnostic_lease(true);
            std::optional<double> resize;
            if ((p->budget.enabled() || collect) && swops::has_timing(*p->renderer)) {
                swops::poll_timing(*p->renderer,
                    [&](int, uint64_t id, double ms) {if(collect&&id>=p->diagFrom)p->diagGpu.add(ms);if(!resize&&p->settings.adaptiveResolution&&!swops::has_graph(*p->renderer)&&!swops::cadence(*p->renderer).renderOnce&&id>=p->budget.minimumFrame)resize=p->resolution.observe(id,ms,p->budget.limit,p->effective_fps(),now);if(p->budget.observe(id,ms)){p->period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1/p->budget.rate));p->due=std::max(now,p->last+p->period);std::print("{}: adaptive FPS {}{}\n", swcon::narrow(p->label), p->budget.rate, p->budget.floor_limited() ? " [floor; budget exceeded]" : "");} });
            }
            if (resize) {
                try {
                    p->adaptive_resize(*resize);
                    std::print("{}: adaptive scale {}\n", swcon::narrow(p->label), *resize);
                } catch (const MultiRenderer::CompositionLost& e) {
                    p->switchStatus = e.what();
                    p->defer(Clock::now());
                    continue;
                } catch (const std::exception& e) {
                    p->resolution.failed();
                    p->switchStatus = std::string("Adaptive resolution disabled after failure: ") + e.what();
                }
                now = Clock::now();
            }
            if (now < p->due) {
                frame_wake(p->due);
                continue;
            }
            if (!p->reserved) {
                DWORD ready = WaitForSingleObject(p->renderer->ready, 0);
                if (ready == WAIT_FAILED) {
                    p->defer(now);
                    // A dead wait handle is a torn-down output, not a decision to stop.
                    if (!p->settings.recovery) p->terminal = true;
                    continue;
                }
                p->reserved = ready == WAIT_OBJECT_0;
            }
            if (!p->reserved) {
                handles.push_back(p->renderer->ready);
                owners.push_back(p.get());
                continue;
            }
            if (gamePause.reasons(Clock::now())) {
                p->reserved = true;
                continue;
            }
            // Already reserved DXGI: wait only for the GPU slot, never block another output.
            try {
                if (!swops::slot_ready(*p->renderer)) {
                    handles.push_back(swops::slot_wait_handle(*p->renderer));
                    owners.push_back(p.get());
                    continue;
                }
            } catch (const std::exception& e) {
                std::cerr << e.what() << '\n';
                p->defer(Clock::now());
                if (!p->settings.recovery) p->terminal = true;
                continue;
            }
            p->reserved = false;
            double dt = p->frame ? std::chrono::duration<double>(now - p->last).count() : 0;
            p->animation += dt;
            p->last = now;
            Constants data{float(swops::width(*p->renderer)), float(swops::height(*p->renderer)), 1, float(p->animation), float(dt), p->frame, {0, 0}};
            try {
                if (p->renderer->uses_cursor()) {
                    const auto sample = pointerCycle.get(p->settings.cursorInput && displayOn && !locked, swparam::read_pointer);
                    p->renderer->set_cursor(swparam::desktop_cursor(sample, p->monitor.area, swops::width(*p->renderer), swops::height(*p->renderer)));
                }
                const int phase = (p->budget.enabled() && (!swops::cadence(*p->renderer).renderOnce || opts.continuous)) || (collect && (!swops::cadence(*p->renderer).renderOnce || opts.continuous)) ? 0 : -1;
                // Only already-due, DXGI-reserved and fence-ready native replay hits enter the
                // batch. Never wait or shift a deadline to join. The Direct3D 11 build never
                // admits an output, so this is a runtime test there.
                if (batchEnabled && pendingCount < pendingBatch.size() && swbatch::candidate(*p->renderer, phase)) {
                    pendingBatch[pendingCount++] = {p.get(), swbatch::item(*p->renderer, data, phase), now};
                    continue;
                }
                p->renderer->draw(data, phase);
                finish_draw(*p, now);
            } catch (const std::exception& e) {
                auto reason = swops::device_removed_reason(*p->renderer);
                const auto* hr = dynamic_cast<const HrError*>(&e);
                bool recoverable = (hr && device_lost(hr->code)) || swops::recoverable_after_failure(*p->renderer, reason);
                if (FAILED(reason) && !device_lost(reason)) recoverable = false;
                // batch_failed uses the same ordering for the same reason: decide
                // terminality before defer() resets the renderer.
                const bool terminal = swops::terminal_on_failure(*p->renderer, p->settings.recovery, recoverable);
                std::cerr << e.what() << '\n';
                p->defer(Clock::now());
                // A lost device or a transient present failure is retried; only an
                // unrecoverable error with recovery switched off stops the output.
                if (terminal) p->terminal = true;
            }
        }
        // Dispatch in this scheduler sweep, before sleeping or pumping messages. Later output
        // maintenance can cost time; no artificial coalescing window.
        if (pendingCount && WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0)
            swbatch::dispatch<swmulti::maxOutputs>(pendingBatch.data(), pendingCount, batch, submit_single, [&](Output& p, Clock::time_point at) { finish_draw(p, at); }, batch_failed);
        pendingCount = 0;
        now = Clock::now();
        if (now - report >= std::chrono::seconds(5)) {
            double elapsed = std::chrono::duration<double>(now - report).count();
            if (!opts.quiet) {
                std::cout << "Multi-output presents/s: " << double(totalPresents) / elapsed << " (all outputs)\n";
                for (auto& p : outputs) std::print("  {}: {} presents/s\n", swcon::narrow(p->label), double(p->intervalPresents) / elapsed);
            }
            for (auto& p : outputs) p->intervalPresents = 0;
            totalPresents = 0;
            report = now;
        }
        if (diagnostics && now - diagnosticAt >= std::chrono::seconds(1)) {
            double elapsed = std::chrono::duration<double>(now - diagnosticAt).count();
            std::ostringstream text;
            text << std::fixed << std::setprecision(2);
            swdiag::Frame metrics;
            metrics.session = diagnosticSession ? diagnosticSession : 1;
            metrics.pid = GetCurrentProcessId();
            metrics.reasons = globalReasons;
            metrics.collecting = collect ? 1u : 0u;
            text << "Engine PID " << GetCurrentProcessId() << " | Global pause:" << (globalReasons & 1 ? " fullscreen" : "") << (globalReasons & 2 ? " application" : "") << (globalReasons & 4 ? " GPU workload" : "") << (globalReasons & 8 ? " GPU warmup" : "") << (globalReasons & 16 ? " screensaver" : "") << (globalReasons & 32 ? " Steam game" : "") << (!globalReasons ? " none" : "") << "\n";
            text << "GPU counter state: " << (gamePause.lastGpu == 0 ? "quiet" : gamePause.lastGpu == 1 ? "busy"
                                                     : gamePause.lastGpu == 2                           ? "warming up"
                                                     : gamePause.lastGpu == 3                           ? "stale, retaining pause"
                                                                                                        : "unavailable")
                 << "\n";
            for (auto& p : outputs) {
                auto state = !p->available ? swdiag::State::Disconnected : !p->renderer ? swdiag::State::Recovering
                    : global                                                            ? swdiag::State::GlobalPause
                    : locked                                                            ? swdiag::State::Locked
                    : !displayOn                                                        ? swdiag::State::DisplayOff
                    : allPaused || p->manualPause                                       ? swdiag::State::ManualPause
                    : p->paused                                                         ? swdiag::State::Occluded
                    : !p->renderer->needs_frame(opts.continuous)                        ? swdiag::State::Static
                                                                                        : swdiag::State::Rendering;
                if (metrics.count < swdiag::maxOutputs) {
                    auto& row = metrics.rows[metrics.count];
                    row.slot = metrics.count++;
                    row.state = state;
                    auto label = swutf8::path(fs::path(p->label));
                    if (label.size() >= sizeof row.label) label = "Monitor " + std::to_string(row.slot + 1);
                    std::memcpy(row.label, label.data(), label.size());
                    row.fps = double(p->diagnosticPresents) / elapsed;
                    row.configured = p->settings.fps;
                    row.target = p->budget.enabled() ? p->budget.rate : p->effective_fps();
                    row.gpuMean = p->diagGpu.mean();
                    row.gpuMax = p->diagGpu.peak();
                    row.gpuSamples = p->diagGpu.count;
                    row.intervalMean = p->diagInterval.mean();
                    row.intervalMax = p->diagInterval.peak();
                    row.intervalSamples = p->diagInterval.count;
                }
                p->diagGpu.clear();
                p->diagInterval.clear();
                text << "\n"
                     << swutf8::path(fs::path(p->label)) << " | " << swutf8::path(fs::path(p->key)) << "\n"
                     << "Active shader: " << swutf8::path(p->path) << "\n";
                text << "Presents/s: " << double(p->diagnosticPresents) / elapsed << " | Target FPS: " << (p->budget.enabled() ? p->budget.rate : p->effective_fps()) << " | Configured FPS: " << p->settings.fps << "\n";
                p->diagnosticPresents = 0;
                if (p->renderer) text << "Configured scale: " << p->settings.scale << " | Adaptive resolution: " << (p->settings.adaptiveResolution ? (swops::has_graph(*p->renderer) ? "ineligible (multipass)" : swops::cadence(*p->renderer).renderOnce ? "ineligible (static)"
                                                                                                                                                              : !p->budget.enabled()                                                                       ? "inactive (no GPU budget)"
                                                                                                                                                              : p->resolution.blocked                                                                      ? "disabled after failure"
                                                                                                                                                                                                                                                           : "enabled")
                                                                                                                                                    : "off")
                                      << "\n"
                                      << swops::width(*p->renderer) << " x " << swops::height(*p->renderer) << (swcolor::hdr_surface(swops::surface(*p->renderer)) ? " HDR" : " SDR") << " | " << (swops::cadence(*p->renderer).renderOnce && !opts.continuous ? "static" : "animated") << "\n";
                text << "State: " << (!p->available ? "disconnected" : !p->renderer       ? "recovering/unavailable"
                                             : global                                     ? "global pause"
                                             : locked                                     ? "session locked"
                                             : !displayOn                                 ? "display off"
                                             : allPaused || p->manualPause                ? "manual pause"
                                             : p->paused                                  ? "occluded"
                                             : !p->renderer->needs_frame(opts.continuous) ? "retained static frame"
                                                                                          : "rendering")
                     << "\n";
                if (p->renderer && p->settings.adaptiveResolution) {
                    text << "Resolution policy: effective scale " << p->resolution.current << " | expensive samples " << p->resolution.expensive << " | cheap samples " << p->resolution.cheap << " | budget " << p->budget.limit << " ms/s | target " << p->effective_fps() << " FPS\n";
                    if (swops::has_timing(*p->renderer)) {
                        const auto counters = swops::timing_counters(*p->renderer);
                        text << "Timing ring: " << (swops::timing_valid(*p->renderer) ? "valid" : "invalid") << " | pending " << counters.pending << " | skipped " << counters.skipped << " | rejected " << counters.rejected << "\n";
                    } else
                        text << "Timing ring: absent\n";
                    if (p->budget.sampled)
                        text << "Estimated full-rate demand: " << p->budget.estimate * p->effective_fps() << " ms/s\n";
                    else
                        text << "No accepted budget samples\n";
                }
                if (p->budget.sampled && p->renderer)
                    text << "Adaptive GPU estimate: " << p->budget.estimate << " ms/frame | Budget: " << p->budget.limit << " ms/s\n";
                else
                    text << "GPU timing: unavailable (no adaptive sample)\n";
                if (!p->switchStatus.empty()) text << p->switchStatus << "\n";
                if (p->playback) text << "Playlist: " << p->activeOccurrence << " | eligible " << p->playback->eligible_count() << "/" << p->playback->item_count() << "\n";
                if (!p->playbackStatus.empty()) text << p->playbackStatus << "\n";
                if (p->pendingPath) text << "Requested: " << swutf8::path(*p->pendingPath) << "\n";
            }
            diagnostics->publish(text.str(), metrics);
            diagnosticAt = now;
        }
        // A readiness event is consumed only for an output whose deadline has arrived.
        // Never wait on a paused swapchain. No per-frame telemetry or busy loop.
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) break;
        rt.wait(handles, wake, owners, wake == nextFrame);
    }
    if (batchEnabled) {
        const double calls = batch.calls ? double(batch.calls) : 1.;
        std::cout << "D3D12 batch: calls=" << batch.calls << " frames=" << batch.frames
                  << " singleton=" << batch.singletons << " max=" << batch.maxWidth
                  << " execute_us/call=" << batch.executeUs / calls << " signal_us/call=" << batch.signalUs / calls << '\n';
    }
    for (auto& p : outputs)
        if (p->renderer) swops::debug_verify(*p->renderer);
    outputs.clear();
    return 0;
}
inline int entry(int argc, wchar_t** argv) {
    if (argc == 2) {
        std::wstring a = argv[1];
        if (a == L"--install-autostart") {
            startup(true);
            std::cout << "ShaderWall sign-in entry installed\n";
            return 0;
        }
        if (a == L"--remove-autostart") {
            startup(false);
            std::cout << "ShaderWall sign-in entry removed\n";
            return 0;
        }
        if (a == L"--autostart-status") {
            auto s = swtray::registered_command();
            std::print("{}\n", s.empty() ? std::string("Not registered") : swcon::narrow(s));
            return 0;
        }
    }
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        auto value = [&]() { return swcli::value(argc, argv, i, a == L"--pause-apps"); };
        if (a == L"--help") {
            std::cout << "Multi-output: ShaderWall --multi|--all [--config FILE|--no-config] [--list|--save-settings|--print-settings] [--monitor N|primary] [--shader FILE] [--fps N] [--scale N] [--hdr|--sdr] [--high-precision-sdr|--standard-sdr] [--packed-hdr|--fp16-hdr] [--pause|--no-pause] [--recover|--no-recovery] [--tray|--no-tray] [--seconds N] [--quiet] [--continuous] [--pause-gpu|--no-pause-gpu] [--pause-apps EXE;EXE] [--pause-fullscreen|--no-pause-fullscreen] [--gpu-budget MS_PER_SECOND]\nAutostart: --install-autostart | --remove-autostart | --autostart-status\n";
            return 0;
        } else if (a == L"--multi") {
        } else if (a == L"--all")
            o.all = true;
        else if (a == L"--tray")
            o.tray = true;
        else if (a == L"--no-tray")
            o.tray = false;
        else if (a == L"--quiet")
            o.quiet = true;
        else if (a == L"--d3d12-debug")
            multiDebug = true;
        else if (a == L"--continuous")
            o.continuous = true;
        else if (a == L"--config") {
            if (o.custom) throw std::runtime_error("Duplicate config");
            o.config = fs::absolute(value());
            o.custom = true;
        } else if (a == L"--no-config")
            o.noConfig = true;
        else if (a == L"--save-settings")
            o.save = true;
        else if (a == L"--print-settings")
            o.print = true;
        else if (a == L"--list")
            o.list = true;
        else if (a == L"--seconds")
            o.seconds = swcli::integer(value());
        else if (a == L"--monitor")
            o.monitor = value();
        else if (a == L"--shader" || a == L"--fps" || a == L"--scale" || a == L"--gpu-budget" || a == L"--pause-apps")
            o.overrides.emplace_back(a, value());
        else if (a == L"--hdr" || a == L"--sdr" || a == L"--high-precision-sdr" || a == L"--standard-sdr" || a == L"--packed-hdr" || a == L"--fp16-hdr" || a == L"--pause" || a == L"--no-pause" || a == L"--recover" || a == L"--no-recovery" || a == L"--pause-fullscreen" || a == L"--no-pause-fullscreen" || a == L"--pause-gpu" || a == L"--no-pause-gpu")
            o.overrides.emplace_back(a, L"");
        else
            throw std::runtime_error("Unsupported multi-output argument; use single-output path for benchmarks, preview and stats");
    }
    if ((o.noConfig && (o.custom || o.save)) || (o.all && !o.monitor.empty()) || swcli::conflicting_commands(o.save, o.print, o.list) || o.seconds < 0 || (o.quiet && (!o.tray || o.save || o.print || o.list)) || ((o.save || o.print || o.list) && o.seconds)) throw std::runtime_error("Conflicting multi-output options");
    if (!o.custom && !o.noConfig) o.config = default_profile();
    std::unique_ptr<SessionLease> quietLease;
    if (o.quiet) {
        quietLease = std::make_unique<SessionLease>(true);
        auto log = default_profile().parent_path() / L"session.log";
        fs::create_directories(log.parent_path());
        swlog::redirect(log);
        std::cout << std::unitbuf;
        FreeConsole();
    }
    swmulti::Config config;
    if (!o.noConfig) {
        if (fs::exists(o.config))
            config = swmulti::load(o.config);
        else if (o.custom && !o.save)
            throw std::runtime_error("Profile does not exist");
        else if (!o.custom && !o.all && fs::exists(swsettings::default_path())) {
            config = swmulti::migrate(swsettings::load(swsettings::default_path()), swsettings::default_path());
        }
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto ds = monitors();
    if (o.list) {
        describe(ds);
        return 0;
    }
    if (o.all) {
        config.all = true;
        config.outputs.erase(std::remove_if(config.outputs.begin(), config.outputs.end(), [](auto& p) { return p.settings.monitor == "primary"; }), config.outputs.end());
    }
    if (!o.monitor.empty()) {
        int n = o.monitor == L"primary" ? select_monitor(ds, L"primary") : swcli::integer(o.monitor);
        if (n < 0 || static_cast<size_t>(n) >= ds.size() || ds[n].id.empty() || select_monitor(ds, ds[n].id) != n) throw std::runtime_error("Monitor unavailable or ambiguous");
        auto selected = config.defaults;
        auto playlist = config.defaultPlaylist;
        for (auto& p : config.outputs)
            if (select_monitor(ds, widen(p.settings.monitor)) == n) {
                selected = p.settings;
                playlist = p.playlist;
            }
        selected.monitor = swutf8::path(fs::path(ds[n].id));
        config.outputs = {{"selected", selected, std::move(playlist)}};
        config.all = false;
    }
    override_settings(config.defaults, o.overrides);
    for (auto& p : config.outputs) override_settings(p.settings, o.overrides);
    if (std::any_of(o.overrides.begin(), o.overrides.end(), [](const auto& arg) { return arg.first == L"--shader"; })) {
        config.defaultPlaylist = swmulti::migrate_playlist(config.defaults, o.config);
        for (auto& p : config.outputs) p.playlist = swmulti::migrate_playlist(p.settings, o.config);
        config.defaults.shader.clear();
        config.defaults.parameters.clear();
        for (auto& p : config.outputs) {
            p.settings.shader.clear();
            p.settings.parameters.clear();
        }
    }
    swmulti::validate(config);
    if (o.save || o.print) {
        if (o.save && config.all) {
            for (size_t i = 0; i < ds.size() && config.outputs.size() < swmulti::maxOutputs; ++i) {
                auto& m = ds[i];
                if (m.id.empty() || select_monitor(ds, m.id) != static_cast<int>(i)) continue;
                bool exists = std::any_of(config.outputs.begin(), config.outputs.end(), [&](auto& p) { return select_monitor(ds, widen(p.settings.monitor)) == static_cast<int>(i); });
                if (!exists) {
                    auto s = config.defaults;
                    s.monitor = swutf8::path(fs::path(m.id));
                    std::string alias = "display-" + std::to_string(i);
                    while (std::any_of(config.outputs.begin(), config.outputs.end(), [&](auto& p) { return swmulti::fold(p.name) == alias; })) alias += "-new";
                    config.outputs.push_back({alias, s, config.defaultPlaylist});
                }
            }
        }
        auto data = swmulti::serialize(config);
        if (o.save) {
            swsettings::atomic_save_bytes(o.config, data);
            std::print("Profile saved: {}\n", swutf8::path(o.config));
        } else
            std::cout << data;
        return 0;
    }
    return run(std::move(config), o);
}
}

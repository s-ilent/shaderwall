#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <wrl/client.h>
#include <filesystem>
#include "console_output.h"
#include "renderer_error.h"
#include "utf8_path.h"
#include <fstream>
#include <iostream>
#include <print>
#include <sstream>
#include <string>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "pacing.h"
#include "gpu_timing.h"
#include "report.h"
#include "telemetry.h"
#include <memory>
#include <cstddef>
#include "shader_source.h"
#include "parameter_file.h"
#include "render_graph.h"
#include "native_shader.h"
#include "hdr_output.h"
#include "settings_win.h"
#include "cli.h"
#include "recovery_policy.h"
#include "multi_settings.h"
#include "editor_win.h"
#include "diagnostics_win.h"
#include <iomanip>
#include "tray.h"
#include <map>
#include <utility>
#include <io.h>
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent;
static UINT taskbarCreated = 0;
static swtray::Tray* activeTray = nullptr;
static bool displayOn = true, locked = false, changed = false, displayChanged = false;
static const GUID displayState = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
static void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        char b[100];
        std::snprintf(b, sizeof b, "%s: HRESULT 0x%08lx", what, (unsigned long)hr);
        throw HrError(hr, b);
    }
}
static BOOL WINAPI ctrl(DWORD code) {
    if (code == CTRL_C_EVENT || code == CTRL_BREAK_EVENT || code == CTRL_CLOSE_EVENT) {
        SetEvent(stopEvent);
        return TRUE;
    }
    return FALSE;
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (taskbarCreated && m == taskbarCreated) {
        changed = true;
        if (activeTray) activeTray->dirty = true;
        return 0;
    }
    if (m == swtray::callback && activeTray) {
        activeTray->menu(b);
        return 0;
    }
    switch (m) {
    case WM_CLOSE: SetEvent(stopEvent); return 0;
    case WM_KEYDOWN:
        if (a == VK_ESCAPE) {
            SetEvent(stopEvent);
            return 0;
        }
        break;
    case WM_MOUSEACTIVATE:
        if (GetWindowLongPtrW(w, GWL_STYLE) & WS_CHILD) return MA_NOACTIVATE;
        break;
    case WM_NCHITTEST:
        if (GetWindowLongPtrW(w, GWL_STYLE) & WS_CHILD) return HTTRANSPARENT;
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT p;
        BeginPaint(w, &p);
        EndPaint(w, &p);
        return 0;
    }
    case WM_DISPLAYCHANGE: displayChanged = true; return 0;
    case WM_POWERBROADCAST:
        if (a == PBT_POWERSETTINGCHANGE) {
            auto* p = reinterpret_cast<POWERBROADCAST_SETTING*>(b);
            if (p && IsEqualGUID(p->PowerSetting, displayState) && p->DataLength >= sizeof(DWORD)) {
                DWORD v;
                std::memcpy(&v, p->Data, sizeof v);
                displayOn = (v != 0);
            }
        }
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (a == WTS_SESSION_LOCK)
            locked = true;
        else if (a == WTS_SESSION_UNLOCK)
            locked = false;
        return 0;
    }
    return DefWindowProcW(w, m, a, b);
}
struct Host {
    HWND parent = nullptr, icons = nullptr;
    bool raised = false;
    HWND prog = nullptr;
    DWORD pid = 0;
};
static BOOL CALLBACK findClassic(HWND w, LPARAM p) {
    if (FindWindowExW(w, nullptr, L"SHELLDLL_DefView", nullptr)) {
        HWND candidate = FindWindowExW(nullptr, w, L"WorkerW", nullptr);
        if (candidate && !FindWindowExW(candidate, nullptr, L"SHELLDLL_DefView", nullptr)) {
            *reinterpret_cast<HWND*>(p) = candidate;
            return FALSE;
        }
    }
    return TRUE;
}
static Host desktop() {
    HWND prog = FindWindowW(L"Progman", nullptr);
    if (!prog) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(prog, &pid);
    if (!pid) return {};
    DWORD_PTR result = 0;
    bool raised = (GetWindowLongPtrW(prog, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0;
    if (raised) {
        SendMessageTimeoutW(prog, 0x052c, 0xD, 1, SMTO_ABORTIFHUNG, 500, &result);
        HWND icons = FindWindowExW(prog, nullptr, L"SHELLDLL_DefView", nullptr);
        if (icons) return {prog, icons, true, prog, pid};
        return {};
    }
    SendMessageTimeoutW(prog, 0x052c, 0, 0, SMTO_ABORTIFHUNG, 500, &result);
    HWND worker = nullptr;
    EnumWindows(findClassic, reinterpret_cast<LPARAM>(&worker));
    // Current shells can create the WorkerW inside Progman instead of as a
    // top-level sibling. The last child sits behind the icons.
    if (!worker && FindWindowExW(prog, nullptr, L"SHELLDLL_DefView", nullptr))
        for (HWND c = FindWindowExW(prog, nullptr, L"WorkerW", nullptr); c; c = FindWindowExW(prog, c, L"WorkerW", nullptr))
            if (!FindWindowExW(c, nullptr, L"SHELLDLL_DefView", nullptr)) {
                worker = c;
                break;
            }
    return {worker, nullptr, false, prog, pid};
}
static bool owned_window(HWND hwnd) { return hwnd && IsWindow(hwnd) && GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId(); }
static bool valid_host(const Host& h, HWND hwnd) {
    if (!h.parent || !IsWindow(h.parent) || !owned_window(hwnd) || GetParent(hwnd) != h.parent || FindWindowW(L"Progman", nullptr) != h.prog) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h.parent, &pid);
    if (pid != h.pid) return false;
    if (h.raised) return IsWindow(h.icons) && FindWindowExW(h.parent, nullptr, L"SHELLDLL_DefView", nullptr) == h.icons;
    return !FindWindowExW(h.parent, nullptr, L"SHELLDLL_DefView", nullptr);
}
#include "monitor_win.h"
static bool safe_order(const Host& h, HWND hwnd) {
    if (!h.raised) return true;
    unsigned count = 0;
    for (HWND w = GetWindow(hwnd, GW_HWNDPREV); w && count < 1024; w = GetWindow(w, GW_HWNDPREV), ++count)
        if (w == h.icons) return true;
    return false;
}
static HWND wallpaper_window(HINSTANCE instance, const Host& host, const Monitor& monitor, bool preview, int outW, int outH) {
    POINT pt{monitor.area.left, monitor.area.top};
    if (host.parent) {
        if (!ScreenToClient(host.parent, &pt)) throw std::runtime_error("Cannot map wallpaper coordinates");
    } else
        pt = {monitor.area.left + 100, monitor.area.top + 100};
    DWORD style = preview ? WS_POPUP : WS_CHILD;
    DWORD ex = WS_EX_NOREDIRECTIONBITMAP | (preview ? 0 : WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW);
    HWND hwnd = CreateWindowExW(ex, L"ShaderWallWindow", swnative::text(swnative::IDS_PREVIEW_CAPTION).c_str(), style, pt.x, pt.y, outW, outH, host.parent, nullptr, instance, nullptr);
    if (!hwnd) throw std::runtime_error("Wallpaper window failed");
    if (!preview && (!valid_host(host, hwnd) || (host.raised && !SetWindowPos(hwnd, host.icons, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)))) {
        DestroyWindow(hwnd);
        throw std::runtime_error("Cannot safely position wallpaper below icons");
    }
    return hwnd;
}
static void pump_messages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) SetEvent(stopEvent);
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
static bool recovery_wait(Clock::time_point until) {
    for (;;) {
        pump_messages();
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) return false;
        auto now = Clock::now();
        if (now >= until) return true;
        if (MsgWaitForMultipleObjectsEx(1, &stopEvent, wait_ms(until, now), QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) throw std::runtime_error("Recovery wait failed");
    }
}
static bool covered(const Monitor& monitor) {
    HWND w = GetForegroundWindow();
    if (!w || IsIconic(w)) return false;
    wchar_t cls[128]{};
    GetClassNameW(w, cls, 128);
    std::wstring c(cls);
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd") return false;
    RECT r{}, i{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) && !GetWindowRect(w, &r)) return false;
    if (!IntersectRect(&i, &r, &monitor.work)) return false;
    double total = double(monitor.work.right - monitor.work.left) * (monitor.work.bottom - monitor.work.top);
    return total > 0 && double(i.right - i.left) * (i.bottom - i.top) >= total * .95;
}
#include "occlusion_win.h"
#include "performance_win.h"
#include "defaults_config.h"
#include "renderer.h"
#include "renderer_ops.h"
#include "renderer_session.h"
#include "backend_probe.h"
#include "cursor_win.h"
#include "multi_controller.h"
#include "version.h"
using swbackend::SingleOutputRenderer;
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2 && std::wstring(argv[1]) == L"--version") {
            std::cout << "ShaderWall " SW_VERSION_LABEL "\n";
            return 0;
        }
        if (argc == 2 && std::wstring(argv[1]) == L"--backend-check") return swprobe::run();
        if (swmulti_win::requested(argc, argv)) return swmulti_win::entry(argc, argv);
        fs::path config;
        bool noConfig = false, customConfig = false, saveSettings = false, printSettings = false;
        // Scan options that select the config before applying ordinary CLI overrides. Skip value operands.
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (a == L"--help") {
                std::cout << "ShaderWall [--multi | --all | --tray] [--install-autostart | --remove-autostart | --autostart-status] (see README)\nSingle-output: ShaderWall [--config FILE | --no-config] [--print-settings | --save-settings] [--shader FILE] [--fps 1..1000] [--scale .1..1] [--monitor N|primary] [--hdr|--sdr] [--high-precision-sdr|--standard-sdr] [--packed-hdr|--fp16-hdr] [--pause|--no-pause] [--recover|--no-recovery] [--preview] [--list] [--hdr-info] [--seconds N] [--stats] [--continuous] [--pause-gpu|--no-pause-gpu] [--pause-apps EXE;EXE] [--pause-fullscreen|--no-pause-fullscreen] [--gpu-budget MS_PER_SECOND] [--benchmark | --benchmark-sweep] [--repeat N] [--phase-seconds N] [--warmup N] [--output prefix] [--no-telemetry] [--resident]\n";
                return 0;
            }
            if (a == L"--config") {
                if (customConfig) throw std::runtime_error("Expected one --config FILE");
                customConfig = true;
                config = fs::absolute(swcli::value(argc, argv, i));
            } else if (a == L"--no-config")
                noConfig = true;
            else if (a == L"--save-settings")
                saveSettings = true;
            else if (a == L"--print-settings")
                printSettings = true;
            else if (a == L"--shader" || a == L"--fps" || a == L"--scale" || a == L"--monitor" || a == L"--seconds" || a == L"--repeat" || a == L"--phase-seconds" || a == L"--warmup" || a == L"--output" || a == L"--gpu-budget" || a == L"--pause-apps") {
                if (++i >= argc) throw std::runtime_error("Missing argument value");
            }
        }
        if (noConfig && (customConfig || saveSettings)) throw std::runtime_error("--no-config cannot be combined with --config or --save-settings");
        if (saveSettings && printSettings) throw std::runtime_error("Choose --save-settings or --print-settings");
        swsettings::Settings settings;
        if (!noConfig) {
            if (!customConfig) config = swsettings::default_path();
            if (fs::exists(config))
                settings = swsettings::load(config);
            else if (customConfig && !saveSettings)
                throw std::runtime_error("Settings file does not exist");
        }
        fs::path path;
        double fps = settings.fps, scale = settings.scale;
        int index = -1;
        bool explicitMonitor = false, numericMonitor = false, preview = false, list = false, pause = settings.pause, hdr = settings.hdr, hdrInfo = false, explicitShader = false, recovery = settings.recovery;
        bool recoveryOverride = false;
        int seconds = 0;
        bool stats = false, continuous = false, benchmark = false, sweep = false, telemetry = true, resident = false;
        bool d3d12Debug = false;
        double removeAfterSeconds = 0;
        int repeats = 0, phaseSeconds = 60, warmup = 15;
        fs::path prefix;
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            auto value = [&]() { return swcli::value(argc, argv, i, a == L"--pause-apps"); };
            if (a == L"--config") {
                (void)value();
            } else if (a == L"--no-config" || a == L"--save-settings" || a == L"--print-settings") {
            } else if (a == L"--fps")
                fps = swcli::number(value());
            else if (a == L"--scale")
                scale = swcli::number(value());
            else if (a == L"--monitor") {
                auto v = value();
                explicitMonitor = true;
                numericMonitor = v != L"primary";
                if (!numericMonitor)
                    index = -1;
                else {
                    index = swcli::integer(v);
                    if (index < 0) throw std::runtime_error("Invalid monitor index");
                }
            } else if (a == L"--seconds")
                seconds = swcli::integer(value());
            else if (a == L"--gpu-budget")
                settings.gpuBudget = swcli::number(value());
            else if (a == L"--pause-apps")
                settings.pauseApps = swutf8::path(fs::path(value()));
            else if (a == L"--pause-gpu" || a == L"--no-pause-gpu")
                settings.pauseGpu = a == L"--pause-gpu";
            else if (a == L"--pause-fullscreen" || a == L"--no-pause-fullscreen")
                settings.pauseFullscreen = a == L"--pause-fullscreen";
            else if (a == L"--d3d12-debug")
                d3d12Debug = true;
            else if (a == L"--d3d12-remove-device-after" && i + 1 < argc)
                removeAfterSeconds = _wtof(argv[++i]);
            else if (a == L"--stats")
                stats = true;
            else if (a == L"--continuous")
                continuous = true;
            else if (a == L"--benchmark")
                benchmark = true;
            else if (a == L"--benchmark-sweep") {
                benchmark = true;
                sweep = true;
            } else if (a == L"--resident")
                resident = true;
            else if (a == L"--no-telemetry")
                telemetry = false;
            else if (a == L"--repeat")
                repeats = swcli::integer(value());
            else if (a == L"--phase-seconds")
                phaseSeconds = swcli::integer(value());
            else if (a == L"--warmup")
                warmup = swcli::integer(value());
            else if (a == L"--output")
                prefix = value();
            else if (a == L"--preview")
                preview = true;
            else if (a == L"--list")
                list = true;
            else if (a == L"--no-pause")
                pause = false;
            else if (a == L"--pause")
                pause = true;
            else if (a == L"--hdr")
                hdr = true;
            else if (a == L"--sdr")
                hdr = false;
            else if (a == L"--high-precision-sdr" || a == L"--standard-sdr")
                settings.highPrecisionSDR = a == L"--high-precision-sdr";
            else if (a == L"--packed-hdr" || a == L"--fp16-hdr")
                settings.packedHDR = a == L"--packed-hdr";
            else if (a == L"--recover" || a == L"--no-recovery") {
                recovery = a == L"--recover";
                recoveryOverride = true;
            } else if (a == L"--hdr-info")
                hdrInfo = true;
            else if (a == L"--shader") {
                path = fs::absolute(value());
                explicitShader = true;
            } else
                throw std::runtime_error("Unknown argument; use --help");
        }
        settings.hdr = hdr;
        settings.fps = fps;
        settings.scale = scale;
        settings.pause = pause;
        settings.recovery = recovery;
        swsettings::validate(settings);
        // The shipped catalogue decides the built-in default and resolves any
        // bundled: assignment. A missing or rejected file degrades to the
        // historical default; it never stops the wallpaper.
        const auto exeDir = shader_source::executable_dir();
        const auto shaderCatalog = swdefaults::load_optional(exeDir / L"defaults.toml");
        if (!shaderCatalog.warning.empty()) std::cerr << shaderCatalog.warning << '\n';
        if (!explicitShader)
            path = swsettings::resolve_shader(settings, config, exeDir, swdefaults::default_payload(shaderCatalog.config, exeDir, settings.hdr),
                swsettings::is_bundled(settings.shader) ? swdefaults::find(shaderCatalog.config, swsettings::bundled_id(settings.shader), exeDir) : fs::path{});
        else
            settings.parameters.clear();
        path = fs::absolute(path).lexically_normal();
        if ((saveSettings || printSettings) && (preview || list || hdrInfo || stats || benchmark || seconds || resident || !prefix.empty())) throw std::runtime_error("Settings commands cannot be combined with transient run modes");
        if (!swrefresh::valid_fps(fps) || !std::isfinite(scale) || scale < .1 || scale > 1 || seconds < 0) throw std::runtime_error("Invalid FPS, scale or duration");
        if (repeats < 0 || repeats > 20 || phaseSeconds < 5 || phaseSeconds > 600 || warmup < 0 || warmup >= phaseSeconds - 2) throw std::runtime_error("Invalid benchmark duration/repeat");
        if (benchmark && (preview || seconds || stats)) throw std::runtime_error("Benchmark requires wallpaper mode; use --phase-seconds rather than --seconds");
        if (resident && (!benchmark || warmup < 2)) throw std::runtime_error("--resident requires a benchmark with at least 2 seconds warmup");
        if (!repeats) repeats = sweep ? 1 : 3;
        if (prefix.empty()) {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            wchar_t b[128];
            swprintf_s(b, 128, L"ShaderWall-%04u%02u%02u-%02u%02u%02u-%lu", unsigned(t.wYear), unsigned(t.wMonth), unsigned(t.wDay), unsigned(t.wHour), unsigned(t.wMinute), unsigned(t.wSecond), GetCurrentProcessId());
            prefix = b;
        }
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        std::wstring targetName = explicitMonitor ? L"primary" : swutf8::widen(settings.monitor);
        std::vector<Monitor> displays;
        Monitor monitor;
        if (!(saveSettings || printSettings) || numericMonitor) {
            displays = monitors();
            if (!(saveSettings || printSettings))
                for (size_t i = 0; i < displays.size(); ++i) std::print("{}: {} {}x{}{}\n", i, swcon::narrow(displays[i].name), displays[i].area.right - displays[i].area.left, displays[i].area.bottom - displays[i].area.top, displays[i].primary ? " (primary)" : "");
            if (list) return 0;
            if (!numericMonitor) index = select_monitor(displays, targetName);
            if (index < 0 || size_t(index) >= displays.size()) throw std::runtime_error("Selected monitor unavailable or ambiguous; use --list and --monitor N|primary");
            monitor = displays[static_cast<size_t>(index)];
            if (numericMonitor) targetName = monitor.id;
        }
        if (saveSettings || printSettings) {
            if (targetName.empty()) throw std::runtime_error("Selected monitor has no unique interface path; select primary instead");
            if (numericMonitor && select_monitor(displays, targetName) != index) throw std::runtime_error("Selected monitor interface path is ambiguous");
            settings.monitor = swutf8::path(fs::path(targetName));
            // Empty shader keeps the shipped default dynamic, and a bundled id
            // stays an id so it follows the catalogue; only an explicit or
            // already-configured path becomes absolute. --print-settings reports
            // the resolved path because it is a diagnostic.
            if (explicitShader || (!settings.shader.empty() && !swsettings::is_bundled(settings.shader)) || printSettings) settings.shader = swutf8::path(path);
            if (saveSettings) {
                if (!fs::is_regular_file(path)) throw std::runtime_error("Cannot save missing shader file");
                (void)shader_source::kind(path);
                swparam::validate_file_overrides(path, settings.parameters);
                swsettings::atomic_save(config, settings);
                std::print("Settings saved: {}\n", swutf8::path(config));
            } else
                std::cout << swsettings::serialize(settings);
            return 0;
        }
        if (!recoveryOverride) recovery = true;
        if (!benchmark) fps = swrefresh::effective(settings.fps, monitor.refreshHz);
        swmulti_win::SessionLease lease(!preview && !hdrInfo);
        const bool canRecover = recovery && !preview && !benchmark && !targetName.empty() && select_monitor(displays, targetName) == index;
        if (recovery && !preview && !benchmark && !canRecover) std::cerr << "Monitor lacks a unique identity; desktop recovery disabled for this run\n";
        std::unique_ptr<swhdr::MonitorProbe> hdrProbe;
        hdrProbe = std::make_unique<swhdr::MonitorProbe>(monitor.name);
        if (hdrInfo) {
            hdrProbe->print_color();
            return 0;
        }
        stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stopEvent) throw std::runtime_error("CreateEvent failed");
        SetConsoleCtrlHandler(ctrl, TRUE);
        // The default timer quantum (15.625 ms) quantises a 50 ms wait up to 62.5 ms, capping the
        // pacer at ~16 FPS. A high-resolution waitable timer holds the deadline without
        // timeBeginPeriod's process-wide request, which would defeat the idle-power premise.
        HANDLE frameTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!frameTimer) std::cerr << "High-resolution timer unavailable; pacing falls back to quantised waits.\n";
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        if (!taskbarCreated) std::cerr << "TaskbarCreated registration failed; polling host identity instead\n";
        HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = instance;
        wc.lpszClassName = L"ShaderWallWindow";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&wc)) throw std::runtime_error("RegisterClass failed");
        HWND control = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"ShaderWallControl", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
        if (!control) throw std::runtime_error("Control window failed");
        auto power = RegisterPowerSettingNotification(control, &displayState, DEVICE_NOTIFY_WINDOW_HANDLE);
        if (!power) std::cerr << "Display notification registration failed: " << GetLastError() << '\n';
        BOOL session = WTSRegisterSessionNotification(control, NOTIFY_FOR_THIS_SESSION);
        if (!session) std::cerr << "Session notification registration failed: " << GetLastError() << '\n';
        Host host = preview ? Host{} : desktop();
        if (!preview && !host.parent && canRecover) {
            swrecovery::Retry startup;
            while (!host.parent && !startup.exhausted()) {
                if (!recovery_wait(Clock::now() + std::chrono::milliseconds(startup.delay_ms()))) return 0;
                if (!displayOn || locked) continue;
                startup.attempted();
                std::cout << "Waiting for desktop host (attempt " << startup.attempts << ")\n";
                host = desktop();
            }
        }
        if (!preview && !host.parent) throw std::runtime_error("No safe desktop host found; try --preview");
        int outW = preview ? 960 : monitor.area.right - monitor.area.left, outH = preview ? 540 : monitor.area.bottom - monitor.area.top;
        HWND hwnd = wallpaper_window(instance, host, monitor, preview, outW, outH);
        bool recoveryFailed = false;
        {
            const bool instrument = benchmark || stats;
            const bool adaptive = !benchmark && settings.gpuBudget > 0;
            swperf::Budget budget;
            budget.reset(fps, adaptive ? settings.gpuBudget : 0);
            swperf::GamePause gamePause;
            if (!benchmark && !preview) gamePause.set_gpu_threshold(settings.pauseGpuThreshold);
            if (!benchmark && !preview) gamePause.add(settings.pauseFullscreen, settings.pauseApps, settings.pauseGpu);
            // The renderer that will draw the result decides the shader toolchain, so
            // the choice follows the effective backend rather than a build flag. It is
            // re-derived below if Direct3D 12 falls back to Direct3D 11.
            const auto requestedBackend = settings.backend == "d3d11" ? swbackend::Backend::D3D11 : swbackend::Backend::D3D12;
            auto toolchain = swshader::toolchain_for(requestedBackend == swbackend::Backend::D3D12);
            auto makeRenderer = [&](double sc) {
                const auto target = hdrProbe->read_presentation(hdr, settings.highPrecisionSDR, preview, settings.packedHDR);
                const auto preferred = settings.backend == "d3d11" ? swbackend::Backend::D3D11 : swbackend::Backend::D3D12;
                swbackend::FallbackNote note;
                auto result = swbackend::make_session(hwnd, UINT(std::max(1.0, std::round(outW * sc))), UINT(std::max(1.0, std::round(outH * sc))), outW, outH, instrument, target.format(), monitor.name, adaptive, d3d12Debug, preferred, note);
                if (note.occurred)
                    std::print("Backend: {} ({}) after {} failed to initialise: {}\n", swbackend::backend_label(note.effective), swbackend::backend_compiler(note.effective), swbackend::backend_label(note.requested), note.reason);
                else
                    std::print("Backend: {} ({})\n", swbackend::backend_label(swbackend::backend_of(*result)), swbackend::backend_compiler(swbackend::backend_of(*result)));
                result->set_display(target.display);
                result->set_exposure(settings.exposureEV);
                return result;
            };
            auto show = [&]() {if(!preview&&!valid_host(host,hwnd))throw std::runtime_error("Desktop host disappeared before show");if(host.raised){if(!SetWindowPos(hwnd,host.icons,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW))throw std::runtime_error("Cannot show below icons");}else ShowWindow(hwnd,preview?SW_SHOW:SW_SHOWNOACTIVATE);if(!preview&&!safe_order(host,hwnd)){if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);throw std::runtime_error("Wallpaper is not below desktop icons");} };
            std::unique_ptr<shader_source::Loaded> benchmarkSource;
            if (benchmark) benchmarkSource = std::make_unique<shader_source::Loaded>(shader_source::prepare(path, stopEvent, toolchain));
            // Reject stale outputs before the report opens its CSVs: a refused start must not leave
            // empty report files behind that make the prefix unusable on the next attempt.
            fs::path snapshotPath, compiledPath;
            if (benchmark) {
                snapshotPath = prefix;
                snapshotPath += L"-shader";
                snapshotPath += shader_source::extension(benchmarkSource->type);
                if (benchmarkSource->type == shader_source::Kind::Glsl || benchmarkSource->type == shader_source::Kind::Json) {
                    compiledPath = prefix;
                    compiledPath += L"-compiled.dxbc";
                }
                if (fs::exists(snapshotPath) || (!compiledPath.empty() && fs::exists(compiledPath))) throw std::runtime_error("Shader snapshot already exists");
            }
            std::unique_ptr<shader_source::Loaded> lastGood;
            auto r = makeRenderer(scale);
            // A backend fallback changes which bytecode the renderer accepts, so the
            // already-prepared benchmark source is rebuilt for the effective one.
            if (swbackend::backend_of(*r) != requestedBackend) {
                toolchain = swshader::toolchain_for(swbackend::backend_of(*r) == swbackend::Backend::D3D12);
                if (benchmarkSource) benchmarkSource = std::make_unique<shader_source::Loaded>(shader_source::prepare(path, stopEvent, toolchain));
            }
            if (benchmark)
                r->load_prepared(*benchmarkSource, settings.parameters);
            else if (canRecover) {
                lastGood = std::make_unique<shader_source::Loaded>(shader_source::prepare(path, stopEvent, toolchain));
                r->load_prepared(*lastGood, settings.parameters);
            } else
                r->load(path, settings.parameters);
            auto desc = swops::adapter_desc(*r);
            std::unique_ptr<Nvml> nv;
            if (instrument) {
                nv = std::make_unique<Nvml>(telemetry, desc);
                std::cout << "Telemetry: " << nv->status << " " << nv->pci << '\n';
            }
            Report results(benchmark, prefix);
            results.outputWidth = outW;
            results.outputHeight = outH;
            results.shaderPath = swutf8::path(fs::absolute(path));
            results.foregroundPause = pause;
            results.surface = swops::surface(*r);
            // Record the transport in the benchmark identity so a measurement can be attributed to
            // a concrete format and colour space rather than to a requested mode.
            results.transport = swops::surface_diagnostics(*r);
            const auto benchmarkRequest = swops::requested_surface(*r);
            auto phases = benchmark ? plan(fps, scale, sweep, repeats, resident) : std::vector<PhaseSpec>{};
            size_t phaseIndex = 0;
            int phase = -1, generation = 0;
            // Bytecode identity evidence is opt-in and scoped per phase, because a benchmark
            // deliberately runs different shaders in different phases and one flat directory
            // would then hold two different programs under the same artifact name.
            std::unique_ptr<swbench::Scope> identity;
            auto begin_identity = [&](int id) {
                identity.reset();
                if (!benchmark || id < 0) return;
                wchar_t flag[2]{};
                if (GetEnvironmentVariableW(L"SHADERWALL_BENCH_IDENTITY", flag, 2) != 1 || flag[0] != L'1') return;
                auto dir = prefix;
                dir += L"-identity-" + std::to_wstring(id);
                identity = std::make_unique<swbench::Scope>(dir, true);
                // Output context both backends agree on, so an A/B pair is comparable even though
                // each renderer knows its own adapter and display state.
                swbench::record("monitor.txt", std::string(monitor.name.begin(), monitor.name.end()));
                swbench::record("extent.txt", std::to_string(outW) + "x" + std::to_string(outH));
            };
            bool complete = false;
            auto start = Clock::now(), phaseStart = start, measureStart = start, sampleAt = start, reportAt = start, poll = start, due = start, last = start, previous = start, loopLast = start, hdrCheck = start + std::chrono::seconds(2), deviceCheck = start, hostCheck = start;
            auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
            double cpuLast = na();
            auto cpuAt = start;
            uint32_t frame = 0, reported = 0;
            double activeTime = 0;
            bool wasPaused = true, havePrevious = false, measuring = false, paused = false, reservedReady = false;
            unsigned lastReasons = 0;
            std::error_code ec;
            auto stamp = fs::last_write_time(path, ec);
            auto changeRate = [&](uint64_t id, double ms) {if(budget.observe(id,ms)){period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1/budget.rate));due=std::max(Clock::now(),last+period);std::cout<<"Adaptive FPS: "<<budget.rate<<" (GPU ms/frame estimate "<<budget.estimate<<")"<<(budget.floor_limited()?" [floor; budget exceeded]":"")<<'\n';} };
            auto drain = [&]() {if(r)swops::poll_timing(*r,[&](int p,uint64_t id,double ms){if(adaptive)changeRate(id,ms);if(benchmark)results.gpu(p,id,ms);else if(stats&&p==generation)results.gpu(phase,id,ms);},[&](int p,uint64_t id,unsigned pass,double ms){if(benchmark)results.pass_gpu(p,id,pass,ms);else if(stats&&p==generation)results.pass_gpu(phase,id,pass,ms);}); };
            auto finish = [&](Clock::time_point now, bool done) {if(phase<0)return;drain();auto& q=results.phases.at(phase);q.residentPrimed=q.spec.kind=="resident"&&frame>0;q.duration=measuring?std::max(0.,std::chrono::duration<double>(now-measureStart).count()):0.;q.complete=done;if(r){const auto c=swops::timing_counters(*r);q.skipped=c.skipped;q.rejected=c.rejected;q.pending=c.pending;}results.print(phase); };
            swrecovery::Retry retry;
            auto attachedAt = Clock::now();
            auto recover = [&](const char* reason) -> bool {
                std::cout << "Recovery requested: " << reason << '\n';
                if (!canRecover) {
                    std::cout << "Recovery disabled for this mode; stopping\n";
                    return false;
                }
                if (owned_window(hwnd)) ShowWindow(hwnd, SW_HIDE);
                if (stats) {
                    finish(Clock::now(), false);
                    results.phases.clear();
                    phase = -1;
                    ++generation;
                }
                r.reset();
                nv.reset();
                if (owned_window(hwnd)) DestroyWindow(hwnd);
                hwnd = nullptr;
                hdrProbe.reset();
                while (!retry.exhausted()) {
                    if (seconds && Clock::now() - start >= std::chrono::seconds(seconds)) return false;
                    // Do not allocate a new renderer while the session is locked or the display is asleep.
                    if (!displayOn || locked || gamePause.reasons(Clock::now())) {
                        if (!recovery_wait(Clock::now() + std::chrono::milliseconds(250))) return false;
                        continue;
                    }
                    auto until = Clock::now() + std::chrono::milliseconds(retry.delay_ms());
                    if (seconds) until = std::min(until, start + std::chrono::seconds(seconds));
                    if (!recovery_wait(until)) return false;
                    if (seconds && Clock::now() - start >= std::chrono::seconds(seconds)) return false;
                    if (!displayOn || locked || gamePause.reasons(Clock::now())) continue;
                    retry.attempted();
                    std::cout << "Recovery attempt " << retry.attempts << '/' << swrecovery::Retry::max_attempts << '\n';
                    try {
                        changed = displayChanged = false;
                        auto available = monitors();
                        int selected = select_monitor(available, targetName);
                        if (selected < 0) throw std::runtime_error("Selected monitor unavailable or ambiguous");
                        monitor = available[static_cast<size_t>(selected)];
                        fps = swrefresh::effective(settings.fps, monitor.refreshHz);
                        hdrProbe = std::make_unique<swhdr::MonitorProbe>(monitor.name);
                        host = desktop();
                        if (!host.parent) throw std::runtime_error("No safe desktop host available");
                        outW = monitor.area.right - monitor.area.left;
                        outH = monitor.area.bottom - monitor.area.top;
                        hwnd = wallpaper_window(instance, host, monitor, false, outW, outH);
                        r = makeRenderer(scale);
                        results.surface = swops::surface(*r);
                        r->load_prepared(*lastGood, settings.parameters);
                        desc = swops::adapter_desc(*r);
                        if (stats) nv = std::make_unique<Nvml>(telemetry, desc);
                        pump_messages();
                        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0 || (seconds && Clock::now() - start >= std::chrono::seconds(seconds))) return false;
                        if (changed || !valid_host(host, hwnd) || !displayOn || locked) throw std::runtime_error("Desktop changed again during attachment");
                        show();
                        if (stats) phase = results.add({"live", fps, scale, 0, 0});
                        begin_identity(phase);
                        attachedAt = Clock::now();
                        due = last = previous = loopLast = reportAt = measureStart = cpuAt = attachedAt;
                        sampleAt = attachedAt + std::chrono::seconds(1);
                        hdrCheck = attachedAt + std::chrono::seconds(2);
                        deviceCheck = hostCheck = attachedAt;
                        cpuLast = stats ? process_cpu_seconds() : na();
                        budget.reset(fps, adaptive ? settings.gpuBudget : 0);
                        period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
                        reservedReady = false;
                        frame = reported = 0;
                        activeTime = 0;
                        wasPaused = true;
                        havePrevious = false;
                        lastReasons = 0;
                        results.outputWidth = outW;
                        results.outputHeight = outH;
                        std::cout << "Recovery attached; animation and feedback reset\n";
                        return true;
                    } catch (const std::exception& e) {
                        std::cerr << "Recovery deferred: " << e.what() << '\n';
                        if (owned_window(hwnd)) ShowWindow(hwnd, SW_HIDE);
                        r.reset();
                        nv.reset();
                        if (owned_window(hwnd)) DestroyWindow(hwnd);
                        hwnd = nullptr;
                        hdrProbe.reset();
                    }
                }
                recoveryFailed = true;
                std::cerr << "Recovery attempts exhausted; exiting without a wallpaper\n";
                return false;
            };
            auto beginPhase = [&]() {
                if (owned_window(hwnd)) ShowWindow(hwnd, SW_HIDE);
                r.reset();
                const auto& p = phases.at(phaseIndex);
                phase = results.add(p);
                begin_identity(phase);
                if (p.kind != "idle") {
                    r = makeRenderer(p.scale);
                    if (swops::surface(*r) != results.surface || swops::requested_surface(*r) != benchmarkRequest) throw std::runtime_error("Display presentation changed during benchmark");
                    if (std::memcmp(&swops::adapter_luid(*r), &desc.AdapterLuid, sizeof(LUID)) != 0) throw std::runtime_error("Rendering adapter changed during benchmark");
                    if (p.kind == "solid")
                        r->load_text("void mainImage(out float4 c,float2 p){c=float4(.025,.045,.065,1);}");
                    else
                        r->load_prepared(*benchmarkSource, settings.parameters);
                    show();
                }
                period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / p.fps));
                phaseStart = Clock::now();
                measureStart = phaseStart + std::chrono::seconds(warmup);
                due = last = previous = loopLast = phaseStart;
                sampleAt = measureStart;
                cpuAt = phaseStart;
                cpuLast = process_cpu_seconds();
                reservedReady = false;
                frame = 0;
                activeTime = 0;
                wasPaused = true;
                havePrevious = false;
                measuring = false;
                std::cout << "Phase " << phaseIndex + 1 << '/' << phases.size() << " " << p.kind << " " << p.fps << " FPS scale " << p.scale << " (warmup " << warmup << " s)\n";
            };
            if (benchmark) {
                shader_source::write(snapshotPath, benchmarkSource->source);
                if (!compiledPath.empty()) shader_source::write(compiledPath, benchmarkSource->compiled_bytes());
                std::print("Benchmark output: {}; minimize console, keep desktop idle.\n", swutf8::path(prefix));
                beginPhase();
                results.save(nv->status, nv->pci, false, warmup, phaseSeconds);
            } else {
                if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) return 0;
                show();
                std::cout << "Internal resolution: " << swops::width(*r) << 'x' << swops::height(*r) << " at <= " << fps << " FPS. Ctrl+C to exit.\n";
                if (stats) {
                    phase = results.add({"live", fps, scale, 0, 0});
                    measuring = true;
                    cpuLast = process_cpu_seconds();
                    sampleAt = Clock::now() + std::chrono::seconds(1);
                }
            }
            while (WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
                pump_messages();
                if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) break;
                auto now = Clock::now();
                if (seconds && now - start >= std::chrono::seconds(seconds)) break;
                retry.healthy(now - attachedAt);
                bool hostInvalid = !owned_window(hwnd);
                if (!preview && now >= hostCheck) {
                    hostCheck = now + std::chrono::milliseconds(250);
                    hostInvalid = hostInvalid || !valid_host(host, hwnd) || !safe_order(host, hwnd);
                }
                if (displayChanged) {
                    displayChanged = false;
                    hdrCheck = now;
                    if (!preview) {
                        try {
                            const auto inventory = monitors();
                            const int selected = select_monitor(inventory, targetName);
                            changed = changed || selected < 0 || !swmulti_win::same(inventory[static_cast<size_t>(selected)], monitor);
                            if (!changed && !benchmark) {
                                monitor.refreshHz = inventory[static_cast<size_t>(selected)].refreshHz;
                                fps = swrefresh::effective(settings.fps, monitor.refreshHz);
                                if (budget.recap(fps)) {
                                    period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / budget.rate));
                                    due = std::max(now, last + period);
                                }
                            }
                        } catch (const MonitorEnumerationError&) {
                            changed = true;
                        }
                    }
                }
                if (changed || hostInvalid) {
                    if (recover("desktop/display topology changed")) continue;
                    break;
                }
                if (hdrProbe && displayOn && !locked && now >= hdrCheck) {
                    hdrCheck = now + std::chrono::seconds(2);
                    try {
                        const auto target = hdrProbe->read_presentation(hdr, settings.highPrecisionSDR, preview, settings.packedHDR);
                        if (benchmark && (target.format() != benchmarkRequest)) throw std::runtime_error("Display presentation changed during benchmark");
                        if (r) {
                            if (r->apply_presentation(target, outW, outH)) {
                                reservedReady = false;
                                budget.reset(fps, adaptive ? settings.gpuBudget : 0, frame);
                                period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
                                due = last = now;
                                results.surface = swops::surface(*r);
                            }
                        }
                    } catch (const std::exception& e) {
                        std::cerr << e.what() << '\n';
                        if (recover("HDR output unavailable")) continue;
                        break;
                    }
                }
                if (r && now >= deviceCheck) {
                    deviceCheck = now + std::chrono::milliseconds(250);
                    auto removed = swops::device_removed_reason(*r);
                    if (FAILED(removed)) {
                        if (!device_lost(removed)) {
                            std::cerr << "Non-recoverable device failure; refusing GPU restart (HRESULT " << std::hex << static_cast<unsigned long>(removed) << std::dec << ")\n";
                            recoveryFailed = true;
                            break;
                        }
                        if (recover("Graphics device removed")) continue;
                        break;
                    }
                }
                if (benchmark && now - phaseStart >= std::chrono::seconds(phaseSeconds)) {
                    if (measuring && (!displayOn || locked || (!preview && pause && covered(monitor)))) results.phases.at(phase).pausedSeconds += std::chrono::duration<double>(now - loopLast).count();
                    finish(now, true);
                    if (++phaseIndex == phases.size()) {
                        complete = true;
                        phase = -1;
                        break;
                    }
                    results.save(nv->status, nv->pci, false, warmup, phaseSeconds);
                    beginPhase();
                    continue;
                }
                if (benchmark && !measuring && now >= measureStart) {
                    measuring = true;
                    measureStart = now;
                    sampleAt = now + std::chrono::seconds(1);
                    cpuAt = now;
                    cpuLast = process_cpu_seconds();
                    havePrevious = false;
                    loopLast = now;
                }
                unsigned global = gamePause.reasons(now);
                if (!benchmark && !global && now >= poll) {
                    poll = now + std::chrono::milliseconds(250);
                    auto t = fs::last_write_time(path, ec);
                    if (!ec && t != stamp) {
                        stamp = t;
                        auto reloadStart = Clock::now();
                        bool wasStatic = !r->needs_frame(continuous);
                        try {
                            if (canRecover) {
                                auto candidate = std::make_unique<shader_source::Loaded>(shader_source::prepare(path, stopEvent, swshader::toolchain_for(swbackend::backend_of(*r) == swbackend::Backend::D3D12)));
                                r->load_prepared(*candidate, settings.parameters);
                                lastGood = std::move(candidate);
                            } else
                                r->load(path, settings.parameters);
                            budget.reset(fps, adaptive ? settings.gpuBudget : 0, frame);
                            period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
                            std::cout << "Shader reloaded\n";
                        } catch (const std::exception& e) {
                            std::cerr << e.what() << " (previous shader retained)\n";
                        }
                        auto reloadEnd = Clock::now();
                        if (wasStatic) {
                            last = due = reloadEnd;
                            havePrevious = false;
                            now = reloadEnd;
                        } else if (shader_source::kind(path) != shader_source::Kind::Hlsl) {
                            last += reloadEnd - reloadStart;
                            due = reloadEnd;
                            havePrevious = false;
                            now = reloadEnd;
                        }
                        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) break;
                    }
                }
                unsigned reasons = (!displayOn ? 1u : 0u) | (locked ? 2u : 0u) | ((!preview && pause && (benchmark ? covered(monitor) : swocclusion::covered(hwnd, monitor.work))) ? 4u : 0u) | (global ? 8u : 0u);
                bool blocked = reasons != 0;
                if (reasons != lastReasons) {
                    std::cout << "Pause reasons:" << (reasons & 1 ? " display-off" : "") << (reasons & 2 ? " session-lock" : "") << (reasons & 4 ? (benchmark ? " foreground-covered" : " monitor-covered") : "") << (reasons & 8 ? " global-application" : "") << (reasons == 0 ? " none" : "") << '\n';
                    lastReasons = reasons;
                }
                bool residentPhase = benchmark && phases[phaseIndex].kind == "resident";
                paused = !r || blocked || (residentPhase && (frame > 0 || measuring));
                const bool staticIdle = r && !r->needs_frame(benchmark || continuous);
                if (instrument && measuring && phase >= 0 && blocked) results.phases.at(phase).pausedSeconds += std::chrono::duration<double>(now - loopLast).count();
                loopLast = now;
                if (paused != wasPaused) {
                    if (!benchmark) std::cout << (paused ? "Paused\n" : "Rendering\n");
                    last = now;
                    due = now;
                    wasPaused = paused;
                    havePrevious = false;
                }
                if (adaptive && !instrument && !blocked) drain();
                if (instrument) {
                    if (!global) drain();
                    if (measuring && now >= sampleAt) {
                        double cpu = process_cpu_seconds(), elapsed = std::chrono::duration<double>(now - cpuAt).count();
                        results.sample(phase, std::chrono::duration<double>(now - measureStart).count(), nv->sample(), elapsed > 0 ? (cpu - cpuLast) * 100 / elapsed : na(), working_set_mib(), r ? r->vram() : na());
                        cpuLast = cpu;
                        cpuAt = now;
                        sampleAt = now + std::chrono::seconds(1);
                    }
                }
                if (!benchmark && now - reportAt >= std::chrono::seconds(5)) {
                    std::cout << "Present calls/s: " << double(frame - reported) / std::chrono::duration<double>(now - reportAt).count() << '\n';
                    reported = frame;
                    reportAt = now;
                    if (stats) {
                        finish(now, true);
                        auto spec = results.phases[0].spec;
                        results.phases.clear();
                        phase = results.add(spec);
                        begin_identity(phase);
                        ++generation;
                        measureStart = now;
                        havePrevious = false;
                        swops::reset_timing_counters(*r);
                    }
                }
                if (!paused && !staticIdle && now >= due) {
                    if (!reservedReady) {
                        HANDLE handles[]{stopEvent, swops::ready(*r)};
                        DWORD wait = MsgWaitForMultipleObjectsEx(2, handles, 250, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                        if (wait == WAIT_OBJECT_0) break;
                        if (wait == WAIT_FAILED) throw std::runtime_error("Frame wait failed");
                        if (wait != WAIT_OBJECT_0 + 1) continue;
                        reservedReady = true;
                    }
                    now = Clock::now();
                    // Validation-only fault injection. ID3D12Device5::RemoveDevice needs the debug
                    // layer, fires once, and removes only this process's device, never a GPU reset.
                    // The Direct3D 11 build has no device5, so this reports it as unavailable.
                    static const auto injectionStart = Clock::now();
                    static bool injected = false;
                    if (d3d12Debug && removeAfterSeconds > 0 && !injected && std::chrono::duration<double>(now - injectionStart).count() >= removeAfterSeconds) {
                        injected = true;
                        if (r && swops::inject_removal(*r))
                            std::cout << "Fault injection: removing the D3D12 device once\n";
                        else
                            std::cout << "Fault injection skipped: ID3D12Device5 unavailable\n";
                    }
                    if (gamePause.reasons(now)) continue;
                    if (benchmark && now - phaseStart >= std::chrono::seconds(phaseSeconds)) continue;
                    if (!swops::frame_ready(*r)) continue;
                    reservedReady = false;
                    double dt = std::chrono::duration<double>(now - last).count();
                    if (frame == 0) dt = 0;
                    activeTime += dt;
                    last = now;
                    Constants data{float(swops::width(*r)), float(swops::height(*r)), 1, float(activeTime), float(dt), frame, {0, 0}};
                    double submit = na(), present = na();
                    bool record = instrument && measuring;
                    try {
                        if (r->uses_cursor()) {
                            swparam::Cursor cursor{};
                            // Benchmarks remain deterministic and never poll input.
                            if (!benchmark && displayOn && !locked) {
                                if (preview)
                                    cursor = swparam::window_cursor(hwnd, swops::width(*r), swops::height(*r));
                                else if (settings.cursorInput)
                                    cursor = swparam::desktop_cursor(swparam::read_pointer(), monitor.area, swops::width(*r), swops::height(*r));
                            }
                            r->set_cursor(cursor);
                        }
                        r->draw(data, (record || (adaptive && (!swops::cadence(*r).renderOnce || continuous))) ? (benchmark ? phase : generation) : -1, record ? &submit : nullptr, record ? &present : nullptr);
                    } catch (const std::exception& e) {
                        auto removed = swops::device_removed_reason(*r);
                        const auto* hr = dynamic_cast<const HrError*>(&e);
                        const bool removal = (hr && device_lost(hr->code)) || device_lost(removed);
                        if (FAILED(removed) && !device_lost(removed)) {
                            std::cerr << "Non-recoverable device failure; refusing GPU restart\n";
                            recoveryFailed = true;
                            break;
                        }
                        if (removal) {
                            if (recover(e.what())) continue;
                            break;
                        }
                        throw;
                    }
                    ++frame;
                    auto finished = Clock::now();
                    if (record) {
                        unsigned missed = unsigned(std::max(Clock::duration::zero(), finished - due) / period);
                        results.frame(phase, frame - 1, std::chrono::duration<double>(now - measureStart).count(), submit, present, havePrevious ? std::chrono::duration<double, std::milli>(now - previous).count() : na(), missed);
                        previous = now;
                        havePrevious = true;
                    }
                    due = next_frame(due, finished, period);
                } else {
                    HANDLE handles[]{stopEvent, frameTimer};
                    DWORD count = 1, ms = (paused || staticIdle) ? 250 : wait_ms(due, now);
                    if (!benchmark && !preview && gamePause.enabled()) ms = std::min<DWORD>(ms, 250);
                    if (frameTimer && !paused && !staticIdle) {
                        auto wakeDue = (!benchmark && !preview && gamePause.enabled()) ? std::min(due, now + std::chrono::milliseconds(250)) : due;
                        long long rel = std::chrono::duration_cast<std::chrono::nanoseconds>(wakeDue - now).count() / 100;
                        if (rel < 1) rel = 1;
                        LARGE_INTEGER t;
                        t.QuadPart = -rel;
                        if (SetWaitableTimer(frameTimer, &t, 0, nullptr, nullptr, FALSE)) {
                            count = 2;
                            ms = INFINITE;
                        } else {
                            std::cerr << "SetWaitableTimer failed; switching to normal waits: " << GetLastError() << '\n';
                            CloseHandle(frameTimer);
                            frameTimer = nullptr;
                        }
                    }
                    if (MsgWaitForMultipleObjectsEx(count, handles, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) throw std::runtime_error("Timer wait failed");
                }
            }
            if (phase >= 0 && instrument) finish(Clock::now(), false);
            if (owned_window(hwnd)) ShowWindow(hwnd, SW_HIDE);
            if (r && !recoveryFailed && SUCCEEDED(swops::device_removed_reason(*r))) swops::debug_verify(*r);
            r.reset();
            if (benchmark) {
                results.save(nv->status, nv->pci, complete, warmup, phaseSeconds);
                std::cout << (complete ? "Benchmark completed.\n" : "Benchmark interrupted; partial results saved.\n");
            }
        }
        if (owned_window(hwnd)) DestroyWindow(hwnd);
        if (session) WTSUnRegisterSessionNotification(control);
        if (power) UnregisterPowerSettingNotification(power);
        DestroyWindow(control);
        SetConsoleCtrlHandler(ctrl, FALSE);
        if (frameTimer) CloseHandle(frameTimer);
        CloseHandle(stopEvent);
        return recoveryFailed ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "ShaderWall: " << e.what() << '\n';
        return 1;
    }
}

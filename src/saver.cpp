// Native Windows .scr entry point. No Explorer attachment, tray, or wallpaper profile writes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include "utf8_path.h"
#include "native_text_win.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>
#include <cstring>
#include <cstdio>
#include <cstddef>
#include <algorithm>
#include "pacing.h"
#include "refresh_win.h"
#include "gpu_timing.h"
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
#include "hdr_output.h"
#include "settings_win.h"
#include "saver_policy.h"
#include "saver_preview_win.h"
#include "defaults_config.h"
#include "parameter_file.h"
#include "cli.h"
#include "saver_coord.h"
#include "saver_ids.h"
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent = nullptr;
static void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
#include "renderer.h"
#include "renderer_ops.h"
#include "deployment_win.h"
#ifdef SW_D3D12_CONSUMERS
#include "d3d12_single.h"
using SaverRenderer = sw12::SingleRenderer;
using SaverGpu = sw12::AdapterGpu;
static bool saverDebug = false;
#else
using SaverRenderer = Renderer;
using SaverGpu = SharedGpu;
#endif
namespace {
constexpr wchar_t cls[] = L"ShaderWallSaverWindow";
const GUID displayState = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
bool full = false, armed = false;
POINT anchor{};
void stop() {
    if (stopEvent) SetEvent(stopEvent);
}
bool stopped() { return WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0; }
void diagnostic(const std::exception& e) {
    auto message = std::string("ShaderWallSaver: ") + e.what() + "\n";
    OutputDebugStringA(message.c_str());
}
void pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) stop();
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
// Dismissal follows input that actually reaches this process. The system's
// last-input timestamp is not a usable signal: cursor bookkeeping elsewhere in
// the session rewrites it many times a second without producing an input event,
// which would dismiss the saver on its first armed frame. A pointer that moves
// past the threshold, or a key, button or wheel event, still ends it.
void mouse_check() {
    if (!full || !armed) return;
    POINT p{};
    if (GetCursorPos(&p) && swsaver::moved(p.x, p.y, anchor.x, anchor.y)) stop();
}
LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    switch (m) {
    case WM_CLOSE:
    case WM_DESTROY: stop(); return 0;
    case WM_DISPLAYCHANGE:
        if (full) stop();
        return 0;
    case WM_ACTIVATEAPP:
        if (full && armed && !a) stop();
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_CHAR:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (full && armed) {
            stop();
            return 0;
        }
        break;
    case WM_MOUSEMOVE: mouse_check(); break;
    case WM_SETCURSOR:
        if (full) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_POWERBROADCAST:
        if (a == PBT_APMSUSPEND) stop();
        if (a == PBT_POWERSETTINGCHANGE) {
            auto* p = reinterpret_cast<POWERBROADCAST_SETTING*>(b);
            if (p && IsEqualGUID(p->PowerSetting, displayState) && p->DataLength >= sizeof(DWORD)) {
                DWORD v = 0;
                std::memcpy(&v, p->Data, sizeof v);
                if (v == 0) stop();
            }
        }
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT p{};
        BeginPaint(w, &p);
        EndPaint(w, &p);
        return 0;
    }
    }
    return DefWindowProcW(w, m, a, b);
}
struct Display {
    RECT rect{};
    std::wstring name;
    bool primary = false;
};
BOOL CALLBACK enumerate(HMONITOR h, HDC, LPRECT, LPARAM p) {
    MONITORINFOEXW i{};
    i.cbSize = sizeof i;
    if (GetMonitorInfoW(h, reinterpret_cast<MONITORINFO*>(&i))) reinterpret_cast<std::vector<Display>*>(p)->push_back({i.rcMonitor, i.szDevice, (i.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}
struct AdapterPool {
    std::map<std::pair<LONG, DWORD>, std::weak_ptr<SaverGpu>> cache;
    std::shared_ptr<SaverGpu> get(const std::wstring& name) {
        ComPtr<IDXGIFactory1> factory;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "adapter factory");
        for (UINT a = 0;; ++a) {
            ComPtr<IDXGIAdapter1> adapter;
            auto hr = factory->EnumAdapters1(a, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            check(hr, "adapter enumeration");
            for (UINT i = 0;; ++i) {
                ComPtr<IDXGIOutput> out;
                hr = adapter->EnumOutputs(i, &out);
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                check(hr, "output enumeration");
                DXGI_OUTPUT_DESC desc{};
                check(out->GetDesc(&desc), "output description");
                if (desc.AttachedToDesktop && name == desc.DeviceName) {
                    DXGI_ADAPTER_DESC1 d{};
                    check(adapter->GetDesc1(&d), "adapter description");
                    auto key = std::make_pair(d.AdapterLuid.HighPart, d.AdapterLuid.LowPart);
                    auto gpu = cache[key].lock();
#ifdef SW_D3D12_CONSUMERS
                    if (!gpu || gpu->poisoned || FAILED(gpu->device->GetDeviceRemovedReason())) {
                        gpu = std::make_shared<SaverGpu>(adapter.Get(), saverDebug);
#else
                    if (!gpu) {
                        gpu = std::make_shared<SaverGpu>(adapter.Get());
#endif
                        cache[key] = gpu;
                    }
                    return gpu;
                }
            }
        }
        throw std::runtime_error("No adapter for screensaver display");
    }
};
struct Output {
    HWND window = nullptr;
    HPOWERNOTIFY power = nullptr;
    std::unique_ptr<SaverRenderer> renderer;
    std::shared_ptr<SaverGpu> gpu;
    bool reserved = false;
    std::unique_ptr<swhdr::MonitorProbe> colorProbe;
    int width = 0, height = 0;
    uint32_t frame = 0;
    Clock::time_point due{}, last{}, start{};
    ~Output() {
        renderer.reset();
        if (power) UnregisterPowerSettingNotification(power);
        if (window && IsWindow(window)) DestroyWindow(window);
    }
};
fs::path config_path() { return swsettings::default_path().parent_path() / L"screensaver.toml"; }
// The shipped catalogue sits beside the executable, not in the user profile.
// Screen Saver Settings lists only the .scr files in System32, so a user who wants
// the saver in that list copies it there, where the install tree does not exist.
// Running it does not require System32: SCRNSAVE.EXE may name any path and Windows
// launches that path on idle. Either way the catalogue must be found, so prefer the
// directory beside the executable and otherwise the per-user install.
fs::path install_root() {
    auto beside = shader_source::executable_dir();
    std::error_code ec;
    if (fs::is_regular_file(beside / L"defaults.toml", ec)) return beside;
    std::wstring buffer(32768, L'\0');
    const DWORD used = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (used && used < buffer.size()) {
        fs::path candidate(buffer.data());
        candidate /= L"ShaderWall";
        candidate /= L"app";
        if (fs::is_regular_file(candidate / L"defaults.toml", ec)) return candidate;
    }
    return beside;
}
fs::path catalog_path() { return install_root() / L"defaults.toml"; }
#ifndef SW_SAVER_TEST
bool open_editor(HWND parent) {
    try {
#ifdef SW_D3D12_CONSUMERS
#ifdef SW_DXC_EXPERIMENT
        auto editor = shader_source::executable_dir() / L"ShaderWallSettingsNative12DXC.exe";
#else
        auto editor = shader_source::executable_dir() / L"ShaderWallSettingsNative12.exe";
#endif
        if (swdeploy::same_filename(swdeploy::module_filename(), L"ShaderWall.scr"))
            editor = shader_source::executable_dir() / L"ShaderWallSettings.exe";
        else if (!fs::is_regular_file(editor))
            editor = shader_source::executable_dir() / L"ShaderWallSettingsD3D12.exe";
        if (!fs::is_regular_file(editor)) editor = shader_source::executable_dir() / L"ShaderWallSettings.exe";
#else
        const auto editor = shader_source::executable_dir() / L"ShaderWallSettings.exe";
#endif
        if (!fs::is_regular_file(editor)) return false;
        const auto directory = editor.parent_path();
        SHELLEXECUTEINFOW launch{};
        launch.cbSize = sizeof launch;
        launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        launch.hwnd = parent;
        launch.lpFile = editor.c_str();
        launch.lpParameters = L"--screensaver";
        launch.lpDirectory = directory.c_str();
        launch.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&launch)) return false;
        if (launch.hProcess) {
            WaitForSingleObject(launch.hProcess, INFINITE);
            CloseHandle(launch.hProcess);
        }
        return true;
    } catch (const std::exception& e) {
        diagnostic(e);
        return false;
    }
}
#endif
swsaver::Config load_config() {
#ifdef SW_SAVER_TEST
    return {};
#else
    auto p = config_path();
    if (!fs::exists(p)) return {};
    return swsaver::parse(swfile::read(p, swsettings::max_bytes, "screensaver settings"));
#endif
}
swcolor::Presentation saver_presentation(Output& o, const swsaver::Config& cfg) {
    if (!o.colorProbe) return swcolor::select_presentation({}, false, false, true);
    try {
        return o.colorProbe->read_presentation(cfg.allowHDR, false, false, cfg.packedHDR);
    } catch (const std::runtime_error& e) {
        diagnostic(e);
        // Missing display metadata must not prevent the ordinary SDR saver.
        return swcolor::select_presentation({}, false, false);
    }
}
void initialize(Output& o, const swsaver::Config& cfg) {
    o.renderer.reset();
    o.reserved = false;
    o.frame = 0;
    const auto w = static_cast<UINT>(std::max(1., std::round(o.width * cfg.scale))), h = static_cast<UINT>(std::max(1., std::round(o.height * cfg.scale)));
    const auto target = saver_presentation(o, cfg);
#ifdef SW_D3D12_CONSUMERS
    if (!o.gpu) o.gpu = std::make_shared<SaverGpu>(nullptr, saverDebug);
    auto r = std::make_unique<SaverRenderer>(o.window, w, h, static_cast<UINT>(o.width), static_cast<UINT>(o.height), false, target.format(), o.gpu, false);
#else
    auto r = std::make_unique<SaverRenderer>(o.window, w, h, static_cast<UINT>(o.width), static_cast<UINT>(o.height), false, target.format(), o.gpu);
#endif
    r->set_display(target.display);
    const auto& path = cfg.shader;
    if (path.empty())
        r->load_text(swsaver::default_shader);
    else {
        try {
            if (swsettings::is_bundled(path)) {
                // Resolve the catalogue id against the install this build runs
                // from, so a bundled screensaver follows shipped updates.
                const auto catalog = swdefaults::load_optional(catalog_path());
                if (!catalog.warning.empty()) diagnostic(std::runtime_error(catalog.warning));
                const auto payload = swdefaults::find(catalog.config, swsettings::bundled_id(path), install_root());
                if (payload.empty()) throw std::runtime_error("Unknown bundled shader id: " + std::string(swsettings::bundled_id(path)));
                r->load(payload, cfg.parameters);
            } else
                r->load(fs::path(swutf8::widen(path)), cfg.parameters);
        } catch (const std::exception& e) {
            diagnostic(e);
            r->load_text(swsaver::default_shader);
        }
    }
    o.renderer = std::move(r);
    o.start = o.last = o.due = Clock::now();
}
int run(HINSTANCE instance, const swsaver::Invocation& inv, const swsaver::Config& cfg) {
    full = inv.mode == swsaver::Mode::Full;
    armed = false;
    HWND parent = reinterpret_cast<HWND>(inv.parent);
    if (!full && (!parent || !IsWindow(parent))) return 1;
    swsaver_coord::Lease saverLease(full);
    shader_source::Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event.h) throw std::runtime_error("Cannot create saver stop event");
    stopEvent = event.h;
    struct Reset {
        ~Reset() {
            armed = false;
            stopEvent = nullptr;
        }
    } reset;
    WNDCLASSW wc{};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = cls;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register saver window class");
    std::vector<Display> ds;
    if (full) {
        if (!EnumDisplayMonitors(nullptr, nullptr, enumerate, reinterpret_cast<LPARAM>(&ds)) || ds.empty() || ds.size() > 32) throw std::runtime_error("Unsupported screensaver monitor topology");
    } else {
        RECT r{};
        if (!GetClientRect(parent, &r) || r.right <= 0 || r.bottom <= 0) return 1;
        MONITORINFOEXW info{};
        info.cbSize = sizeof info;
        const auto monitor = MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST);
        const bool known = monitor && GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&info));
        ds.push_back({r, known ? info.szDevice : L"", true});
    }
    AdapterPool adapters;
    std::vector<std::unique_ptr<Output>> outputs;
    HWND primary = nullptr;
    for (auto& d : ds) {
        auto o = std::make_unique<Output>();
        o->width = d.rect.right - d.rect.left;
        o->height = d.rect.bottom - d.rect.top;
        if (o->width <= 0 || o->height <= 0) throw std::runtime_error("Invalid screensaver display geometry");
        DWORD style = full ? WS_POPUP : WS_CHILD;
        DWORD ex = WS_EX_NOREDIRECTIONBITMAP | (full ? WS_EX_TOPMOST | WS_EX_TOOLWINDOW : 0);
        o->window = CreateWindowExW(ex, cls, swnative::text(swnative::IDS_SAVER_CAPTION).c_str(), style, d.rect.left, d.rect.top, o->width, o->height, parent, nullptr, instance, nullptr);
        if (!o->window) throw std::runtime_error("Cannot create screensaver window");
        if (d.primary) primary = o->window;
        if (full) {
            o->power = RegisterPowerSettingNotification(o->window, &displayState, DEVICE_NOTIFY_WINDOW_HANDLE);
            o->colorProbe = std::make_unique<swhdr::MonitorProbe>(d.name);
        }
        try {
#ifdef SW_D3D12_CONSUMERS
            if (!d.name.empty()) o->gpu = adapters.get(d.name);
#else
            if (full) o->gpu = adapters.get(d.name);
#endif
            initialize(*o, cfg);
        } catch (const std::exception& e) {
            diagnostic(e);
            return 1;
        }
        outputs.push_back(std::move(o));
        pump();
        if (stopped()) return 0;
    }
    if (full && !std::all_of(outputs.begin(), outputs.end(), [](auto& o) { return bool(o->renderer); })) return 1;
    if (full) {
        if (!primary) primary = outputs.front()->window;
        // The anchor is the pointer position the saver appears at, not the one at
        // launch: initialisation waits on the first frame's shader work, and a
        // pointer that moved during it has not seen anything to dismiss yet.
        if (!GetCursorPos(&anchor)) return 1;
        for (auto& o : outputs)
            if (o->window != primary) ShowWindow(o->window, SW_SHOWNOACTIVATE);
        ShowWindow(primary, SW_SHOW);
        pump();
        armed = true;
        mouse_check();
    } else
        ShowWindow(outputs.front()->window, SW_SHOWNOACTIVATE);
    const auto rates = swrefresh::active_rates();
    double ceiling = swrefresh::maxFps;
    for (const auto& d : ds) ceiling = std::min(ceiling, swrefresh::sanitize(swrefresh::rate_for(rates, d.name.c_str())));
    const auto fps = swrefresh::effective(cfg.fps, ceiling);
    auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
    shader_source::Handle timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    auto inspect = Clock::now(), colorPoll = inspect + std::chrono::seconds(2);
    for (auto& o : outputs) o->start = o->last = o->due = inspect;
    while (!stopped()) {
        pump();
        if (stopped()) break;
        auto now = Clock::now();
        if (now >= inspect) {
            inspect = now + std::chrono::milliseconds(100);
            mouse_check();
            if (!full) {
                auto& o = *outputs.front();
                RECT r{};
                if (!IsWindow(parent) || !IsWindow(o.window) || !GetClientRect(parent, &r)) break;
                if (r.right <= 0 || r.bottom <= 0) {
                    o.renderer.reset();
                    o.width = o.height = 0;
                } else if (r.right != o.width || r.bottom != o.height) {
                    o.width = r.right;
                    o.height = r.bottom;
                    if (!SetWindowPos(o.window, nullptr, 0, 0, o.width, o.height, SWP_NOZORDER | SWP_NOACTIVATE)) break;
                    initialize(o, cfg);
                }
            } else
                for (auto& o : outputs)
                    if (!IsWindow(o->window)) stop();
        }
        if (stopped()) break;
        if (full && now >= colorPoll) {
            colorPoll = now + std::chrono::seconds(2);
            for (auto& o : outputs) {
                if (!o->renderer) continue;
                try {
                    const auto target = saver_presentation(*o, cfg);
                    if (o->renderer->apply_presentation(target, static_cast<UINT>(o->width), static_cast<UINT>(o->height))) {
                        // The replacement swapchain has a different frame-latency handle.
                        o->reserved = false;
                        o->due = now;
                    }
                } catch (const std::exception& e) {
                    diagnostic(e);
                    stop();
                    break;
                }
            }
        }
        if (stopped()) break;
        for (auto& o : outputs) {
            if (!o->renderer || !o->renderer->needs_frame() || now < o->due) continue;
            DWORD ready = o->reserved ? WAIT_OBJECT_0 : WaitForSingleObject(o->renderer->ready, 0);
            if (ready == WAIT_FAILED) throw std::runtime_error("Saver frame wait failed");
            if (ready != WAIT_OBJECT_0) continue;
#ifdef SW_D3D12_CONSUMERS
            o->reserved = true;
            if (!o->renderer->slot_ready()) continue;
#endif
            o->reserved = false;
            auto t = Clock::now();
            double dt = o->frame ? std::chrono::duration<double>(t - o->last).count() : 0;
            Constants data{float(swops::width(*o->renderer)), float(swops::height(*o->renderer)), 1, float(std::chrono::duration<double>(t - o->start).count()), float(dt), o->frame, {0, 0}};
            o->renderer->draw(data);
            ++o->frame;
            o->last = t;
            o->due = next_frame(o->due, Clock::now(), period);
            pump();
            if (stopped()) break;
        }
        if (stopped()) break;
        now = Clock::now();
        auto until = inspect;
        std::vector<HANDLE> waits{stopEvent};
        std::vector<Output*> owners;
        for (auto& o : outputs)
            if (o->renderer && o->renderer->needs_frame()) {
                if (o->due > now)
                    until = std::min(until, o->due);
                else if (!o->reserved) {
                    waits.push_back(o->renderer->ready);
                    owners.push_back(o.get());
#ifdef SW_D3D12_CONSUMERS
                } else if (!o->renderer->slot_ready()) {
                    waits.push_back(o->renderer->slot_wait_handle());
                    owners.push_back(o.get());
#endif
                } else
                    until = now;
            }
        DWORD ms = wait_ms(until, now);
        bool high = false;
        if (timer.h && until > now) {
            LARGE_INTEGER t{};
            t.QuadPart = -std::max<LONGLONG>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(until - now).count() / 100);
            if (SetWaitableTimer(timer.h, &t, 0, nullptr, nullptr, FALSE)) {
                waits.push_back(timer.h);
                high = true;
                ms = INFINITE;
            }
        }
        DWORD result = MsgWaitForMultipleObjectsEx(static_cast<DWORD>(waits.size()), waits.data(), ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (high) CancelWaitableTimer(timer.h);
        if (result == WAIT_FAILED) throw std::runtime_error("Saver message wait failed");
        if (result > WAIT_OBJECT_0 && result < WAIT_OBJECT_0 + 1 + owners.size()) owners[result - WAIT_OBJECT_0 - 1]->reserved = true;
    }
    armed = false;
#ifdef SW_D3D12_CONSUMERS
    for (auto& o : outputs)
        if (o->renderer) o->renderer->verify_debug();
#endif
    return 0;
}
std::wstring edit(HWND w, int id) {
    HWND e = GetDlgItem(w, id);
    int n = GetWindowTextLengthW(e);
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    int used = GetWindowTextW(e, s.data(), n + 1);
    s.resize(static_cast<size_t>(used));
    return s;
}
void populate(HWND w, const swsaver::Config& c) {
    const auto shaderPath = swutf8::widen(c.shader);
    SetDlgItemTextW(w, IDC_SHADER, shaderPath.c_str());
    SetDlgItemTextW(w, IDC_FPS, std::to_wstring(c.fps).c_str());
    SetDlgItemTextW(w, IDC_SCALE, std::to_wstring(c.scale).c_str());
    CheckDlgButton(w, IDC_ENABLE_HDR, c.allowHDR ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(w, IDC_PACKED_HDR, c.packedHDR ? BST_CHECKED : BST_UNCHECKED);
}
// Control ids in the dialog template are stable, so the text is set at run time
// rather than baked into one template per language. The template keeps English
// strings for its own fallback and for the resource editor.
void apply_language(HWND w) {
    SetWindowTextW(w, swnative::text(swnative::IDS_SAVER_CAPTION).c_str());
    SetDlgItemTextW(w, IDC_SHADER_LABEL, swnative::text(swnative::IDS_SAVER_SHADER_LABEL).c_str());
    SetDlgItemTextW(w, IDC_BROWSE_SHADER, swnative::text(swnative::IDS_SAVER_BROWSE).c_str());
    SetDlgItemTextW(w, IDC_ENABLE_HDR, swnative::text(swnative::IDS_SAVER_ALLOW_HDR).c_str());
    SetDlgItemTextW(w, IDC_PACKED_HDR, swnative::text(swnative::IDS_SAVER_PACKED_HDR).c_str());
    SetDlgItemTextW(w, IDC_FPS_LABEL, swnative::text(swnative::IDS_SAVER_FPS_LABEL).c_str());
    SetDlgItemTextW(w, IDC_SCALE_LABEL, swnative::text(swnative::IDS_SAVER_SCALE_LABEL).c_str());
    SetDlgItemTextW(w, IDC_NOTE, swnative::text(swnative::IDS_SAVER_NOTE).c_str());
    SetDlgItemTextW(w, IDC_RESET, swnative::text(swnative::IDS_SAVER_DEFAULTS).c_str());
    SetDlgItemTextW(w, IDOK, swnative::text(swnative::IDS_SAVER_OK).c_str());
    SetDlgItemTextW(w, IDCANCEL, swnative::text(swnative::IDS_SAVER_CANCEL).c_str());
}
void browse(HWND w, int id) {
    std::wstring path(32768, L'\0');
    // The filter is a double-null terminated list, so the translated names are
    // joined here rather than pasted into one literal.
    const std::wstring shaderName = swnative::text(swnative::IDS_SAVER_FILTER_SHADERS);
    const std::wstring allName = swnative::text(swnative::IDS_SAVER_FILTER_ALL);
    std::wstring filter;
    filter += shaderName;
    filter += L"\0*.hlsl;*.swg\0";
    filter += allName;
    filter += L"\0*.*\0";
    filter.push_back(L'\0');
    OPENFILENAMEW of{};
    of.lStructSize = sizeof of;
    of.hwndOwner = w;
    of.lpstrFilter = filter.c_str();
    of.lpstrFile = path.data();
    of.nMaxFile = static_cast<DWORD>(path.size());
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of)) SetDlgItemTextW(w, id, path.c_str());
}
INT_PTR CALLBACK config_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    try {
        if (m == WM_INITDIALOG) {
            auto* c = reinterpret_cast<swsaver::Config*>(b);
            SetWindowLongPtrW(w, DWLP_USER, reinterpret_cast<LONG_PTR>(c));
            populate(w, *c);
            apply_language(w);
            return TRUE;
        }
        if (m == WM_COMMAND) {
            switch (LOWORD(a)) {
            case IDCANCEL: EndDialog(w, 0); return TRUE;
            case IDC_RESET:
                SetWindowLongPtrW(w, DWLP_USER, 0);
                populate(w, {});
                return TRUE;
            case IDC_BROWSE_SHADER: browse(w, IDC_SHADER); return TRUE;
            case IDOK: {
                swsaver::Config c;
                c.shader = swutf8::path(fs::path(edit(w, IDC_SHADER)));
                const auto* previous = reinterpret_cast<const swsaver::Config*>(GetWindowLongPtrW(w, DWLP_USER));
                if (previous && c.shader == previous->shader) c.parameters = previous->parameters;
                c.fps = swcli::number(edit(w, IDC_FPS));
                c.scale = swcli::number(edit(w, IDC_SCALE));
                c.allowHDR = IsDlgButtonChecked(w, IDC_ENABLE_HDR) == BST_CHECKED;
                c.packedHDR = IsDlgButtonChecked(w, IDC_PACKED_HDR) == BST_CHECKED;
                swsaver::validate(c);
                // A bundled id is checked against the install catalogue; a path
                // must exist so the saver never starts on a missing file.
                auto resolved = c.shader;
                if (!resolved.empty()) {
                    if (swsettings::is_bundled(resolved)) {
                        const auto catalog = swdefaults::load(catalog_path());
                        const auto* entry = catalog.find(swsettings::bundled_id(resolved));
                        if (!entry) throw std::runtime_error("Unknown bundled shader id: " + std::string(swsettings::bundled_id(resolved)));
                        resolved = swutf8::path(catalog.payload(*entry, install_root()));
                    }
                    const auto file = fs::path(swutf8::widen(resolved));
                    if (!fs::is_regular_file(file)) throw std::runtime_error("Selected shader file does not exist");
                    swparam::validate_file_overrides(file, c.parameters);
                }
                swsettings::atomic_save_bytes(config_path(), swsaver::serialize(c));
                EndDialog(w, 0);
                return TRUE;
            }
            }
        }
    } catch (const std::exception& e) {
        MessageBoxA(w, e.what(), "ShaderWall screensaver", MB_OK | MB_ICONERROR);
        return TRUE;
    }
    return FALSE;
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    try {
        int argc = 0;
        auto raw = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!raw) return 1;
        std::vector<std::wstring> args;
        try {
            for (int i = 1; i < argc; ++i) args.emplace_back(raw[i]);
        } catch (...) {
            LocalFree(raw);
            throw;
        }
        LocalFree(raw);
#ifdef SW_D3D12_CONSUMERS
        auto debug = std::find(args.begin(), args.end(), L"--d3d12-debug");
        if (debug != args.end()) {
            saverDebug = true;
            args.erase(debug);
        }
#endif
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (args.size() == 3 && args[0] == L"--preview-config") {
            auto cfg = swspreview::read(reinterpret_cast<HANDLE>(swsaver::handle(args[1])), static_cast<size_t>(swsaver::handle(args[2])));
            return run(instance, {swsaver::Mode::Full, 0}, cfg);
        }
        auto inv = swsaver::parse_args(std::move(args));
#ifndef SW_SAVER_TEST
        if (inv.mode == swsaver::Mode::Config) {
            HWND parent = reinterpret_cast<HWND>(inv.parent);
            if (parent && !IsWindow(parent)) return 1;
            if (open_editor(parent)) return 0;
        }
#endif
        swsaver::Config cfg;
        try {
            cfg = load_config();
        } catch (const std::exception& e) {
            diagnostic(e);
            if (inv.mode == swsaver::Mode::Config) MessageBoxA(nullptr, "Settings could not be loaded. Defaults will be shown; OK replaces the file.", "ShaderWall screensaver", MB_OK | MB_ICONWARNING);
        }
        if (inv.mode == swsaver::Mode::Config) {
            HWND parent = reinterpret_cast<HWND>(inv.parent);
            if (parent && !IsWindow(parent)) return 1;
            return DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_SAVER), parent, config_proc, reinterpret_cast<LPARAM>(&cfg)) == -1 ? 1 : 0;
        }
        return run(instance, inv, cfg);
    } catch (const std::exception& e) {
        diagnostic(e);
        return 1;
    }
}

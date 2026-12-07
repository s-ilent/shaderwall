#pragma once
#include "win_handle.h"
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <dwmapi.h>
#include <chrono>
#include <iostream>
#include <filesystem>
#include <utility>
#include "pacing.h"
#include "performance_policy.h"
#include "workload_win.h"
#include "saver_coord.h"
#include "steam_win.h"
#include "utf8_path.h"
namespace swperf {
inline bool fullscreen_rect(const RECT& window, const RECT& monitor) {
    // Cover the entire physical monitor, not merely the work area. Tolerance is
    // for invisible frame borders, not a percentage of the screen.
    return window.left <= monitor.left + 2 && window.top <= monitor.top + 2 && window.right >= monitor.right - 2 && window.bottom >= monitor.bottom - 2;
}
inline bool fullscreen_now() {
    QUERY_USER_NOTIFICATION_STATE state{};
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) && (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_NOT_PRESENT || state == QUNS_PRESENTATION_MODE)) return true;
    HWND w = GetForegroundWindow();
    if (!w || !IsWindowVisible(w) || IsIconic(w)) return false;
    wchar_t cls[128]{};
    GetClassNameW(w, cls, 128);
    std::wstring c(cls);
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd" || c == L"ShaderWallWindow") return false;
    // Normal maximized decorated windows aren't games, even with auto-hide taskbars.
    if (IsZoomed(w) && (GetWindowLongPtrW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return false;
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) && !GetWindowRect(w, &r)) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    return GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi) && fullscreen_rect(r, mi.rcMonitor);
}
// Result false = snapshot failure (leave caller's last-known state untouched).
inline bool scan(const std::vector<std::wstring>& rules, bool& matched) {
    matched = false;
    if (rules.empty()) return true;
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return false;
    swwin::Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    BOOL ok = Process32FirstW(snapshot.h, &entry);
    while (ok) {
        for (const auto& name : rules)
            if (CompareStringOrdinal(entry.szExeFile, -1, name.c_str(), -1, TRUE) == CSTR_EQUAL) {
                DWORD other = 0;
                if (ProcessIdToSessionId(entry.th32ProcessID, &other) && other == session) {
                    matched = true;
                    return true;
                }
            }
        ok = Process32NextW(snapshot.h, &entry);
    }
    DWORD error = GetLastError();
    return error == ERROR_NO_MORE_FILES;
}
struct GamePause {
    bool saverEnabled = false, saver = false;
    Clock::time_point nextSaver{};
    bool fullscreenEnabled = false, fullscreen = false, application = false, warned = false, gpuEnabled = false;
    double gpuThreshold = 15.0;
    GpuWatch gpu;
    swsteam::Watch steam;
    int lastGpu = 2;
    std::vector<std::wstring> rules;
    Clock::time_point nextWindow{}, nextProcess{};
    PauseLatch latch;
    unsigned logged = 0;
    // Other applications count as contending above this share of one engine.
    void set_gpu_threshold(double percent) noexcept {
        gpuThreshold = percent;
        gpu.set_threshold(percent);
    }
    void add(bool full, const std::string& apps, bool automatic) {
        saverEnabled = true;
        fullscreenEnabled |= full;
        gpuEnabled |= automatic;
        for (auto& name : names(apps)) {
            auto w = swutf8::widen(name);
            if (std::none_of(rules.begin(), rules.end(), [&](const auto& old) { return CompareStringOrdinal(old.c_str(), -1, w.c_str(), -1, TRUE) == CSTR_EQUAL; })) rules.push_back(std::move(w));
        }
    }
    bool enabled() const noexcept { return saverEnabled || gpuEnabled || fullscreenEnabled || !rules.empty(); }
    unsigned reasons(Clock::time_point now) {
        if (saverEnabled && now >= nextSaver) {
            nextSaver = now + std::chrono::milliseconds(250);
            saver = swsaver_coord::active();
        }
        if (fullscreenEnabled && now >= nextWindow) {
            nextWindow = now + std::chrono::milliseconds(250);
            fullscreen = fullscreen_now();
        }
        if (!rules.empty() && now >= nextProcess) {
            nextProcess = now + std::chrono::seconds(1);
            bool found = false;
            if (scan(rules, found)) {
                application = found;
                warned = false;
            } else if (!warned) {
                std::cerr << "Pause application scan unavailable; retaining last known state\n";
                warned = true;
            }
        }
        int state = gpuEnabled ? gpu.read() : 0;
        if (gpuEnabled && state != lastGpu) {
            if (state < 0 || state == 3)
                std::cerr << "GPU workload counters unavailable; " << (state == 3 ? "retaining recent pause" : "automatic detection temporarily unavailable") << '\n';
            else if (lastGpu < 0 || lastGpu == 3)
                std::cout << "GPU workload counters restored\n";
            lastGpu = state;
        }
        bool game = gpuEnabled && steam.read();
        unsigned active = latch.update((fullscreen ? 1u : 0u) | (application ? 2u : 0u) | ((state == 1 || state == 3) ? 4u : 0u) | (state == 2 ? 8u : 0u) | (saver ? 16u : 0u) | (game ? 32u : 0u), now);
        if (active != logged) {
            std::cout << "Global pause:" << (active & 1 ? " fullscreen/presentation" : "") << (active & 2 ? " application-running" : "") << (active & 4 ? " gpu-workload" : "") << (active & 8 ? " gpu-counter-warmup" : "") << (active & 16 ? " screensaver" : "") << (active & 32 ? " steam-game" : "") << (!active ? " none" : "") << '\n';
            logged = active;
        }
        return active;
    }
};
}

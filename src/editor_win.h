#pragma once
#include <windows.h>
#include "win_handle.h"
#include "editor_model.h"
namespace sweditor {
// Per-profile, per-session notification. The engine reads its own file, never
// trusts data sent by another process, and only applies the compatible subset.
inline std::wstring event_name(const fs::path& path) {
    auto s = fs::absolute(path).lexically_normal().wstring();
    if (!s.empty()) CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    uint64_t h = 14695981039346656037ull;
    for (wchar_t c : s) {
        h ^= static_cast<uint16_t>(c);
        h *= 1099511628211ull;
    }
    return L"Local\\ShaderWall.ProfileChanged." + std::to_wstring(h);
}
inline bool notify(const fs::path& path) {
    swwin::Handle h(OpenEventW(EVENT_MODIFY_STATE, FALSE, event_name(path).c_str()));
    return h.valid() && SetEvent(h.h) != FALSE;
}
inline constexpr UINT settings_activate = WM_APP + 18;
inline std::wstring settings_tag(const fs::path& path) { return event_name(path) + L".Settings"; }
struct SettingsSearch {
    const wchar_t* tag;
    HWND found = nullptr;
};
inline BOOL CALLBACK find_settings_window(HWND w, LPARAM param) noexcept {
    auto& search = *reinterpret_cast<SettingsSearch*>(param);
    if (!GetPropW(w, search.tag) || !IsWindowVisible(w)) return TRUE;
    search.found = w;
    return FALSE;
}
inline bool activate_settings(const fs::path& path, bool screensaver) {
    const auto tag = settings_tag(path);
    SettingsSearch search{tag.c_str()};
    EnumWindows(find_settings_window, reinterpret_cast<LPARAM>(&search));
    if (!search.found) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(search.found, &pid);
    if (pid) AllowSetForegroundWindow(pid);
    // The receiving UI thread handles the page selection, restoring and focus.
    return PostMessageW(search.found, settings_activate, screensaver ? 1 : 0, 0) != FALSE;
}
struct SettingsLease {
    swwin::Handle mutex;
    bool owned = false;
    explicit SettingsLease(const fs::path& path) : mutex(CreateMutexW(nullptr, FALSE, settings_tag(path).c_str())) {
        if (!mutex.valid()) throw std::runtime_error("Cannot create settings ownership mutex");
    }
    ~SettingsLease() {
        if (owned) ReleaseMutex(mutex.h);
    }
    bool acquire(const fs::path& path, bool screensaver) {
        // A second invocation can arrive before the first has created its UI.
        // Wait only in the short-lived editor process, never the resident engine.
        for (unsigned attempt = 0; attempt < 200; ++attempt) {
            if (activate_settings(path, screensaver)) return false;
            const auto result = WaitForSingleObject(mutex.h, 50);
            if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) {
                owned = true;
                return true;
            }
            if (result != WAIT_TIMEOUT) throw std::runtime_error("Cannot acquire settings ownership");
        }
        throw std::runtime_error("Settings is already opening");
    }
};
}

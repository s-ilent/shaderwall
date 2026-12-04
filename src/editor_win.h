#pragma once
#include <windows.h>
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
    HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, event_name(path).c_str());
    if (!h) return false;
    bool ok = SetEvent(h) != FALSE;
    CloseHandle(h);
    return ok;
}
}

#pragma once
#include <windows.h>
#include <stdexcept>
namespace swsaver_coord {
inline constexpr wchar_t name[] = L"Local\\ShaderWall.FullscreenSaver.v1";
// Own the mutex on the saver message thread for its entire fullscreen lifetime.
// A crash releases ownership; observers never keep a stale named object alive.
class Lease {
    HANDLE h = nullptr;

  public:
    explicit Lease(bool full, const wchar_t* key = name) {
        if (!full) return;
        h = CreateMutexW(nullptr, TRUE, key);
        DWORD error = GetLastError();
        if (!h) throw std::runtime_error("Cannot create screensaver coordination mutex");
        if (error != ERROR_ALREADY_EXISTS) return;
        DWORD r = WaitForSingleObject(h, 0);
        if (r != WAIT_OBJECT_0 && r != WAIT_ABANDONED) {
            CloseHandle(h);
            h = nullptr;
            throw std::runtime_error("Another fullscreen screensaver owns the coordination mutex");
        }
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    ~Lease() {
        if (h) {
            ReleaseMutex(h);
            CloseHandle(h);
        }
    }
};
inline bool active(const wchar_t* key = name) noexcept {
    HANDLE h = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, key);
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED; // fail conservatively across desktops
    DWORD r = WaitForSingleObject(h, 0);
    if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED) ReleaseMutex(h);
    CloseHandle(h);
    return r != WAIT_OBJECT_0 && r != WAIT_ABANDONED;
}
}

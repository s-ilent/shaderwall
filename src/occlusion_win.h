#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <vector>
#include <string>
#include <unordered_set>
#include "pacing.h"
#include "occlusion_policy.h"
namespace swocclusion {
inline Rect rect(RECT r) { return {r.left, r.top, r.right, r.bottom}; }
inline bool opaque_candidate(HWND w, Rect& result) {
    if (!IsWindowVisible(w) || IsIconic(w)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return false;
    auto ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP)) return false;
    wchar_t cls[128]{};
    if (!GetClassNameW(w, cls, 128)) return false;
    std::wstring c(cls);
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd" || c == L"SHELLDLL_DefView") return false;
    DWORD cloaked = 0;
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || cloaked) return false;
    // A custom window region can contain holes; never substitute its bounds.
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (!region) return false;
    int kind = GetWindowRgn(w, region);
    DeleteObject(region);
    if (kind != ERROR) return false;
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) return false;
    // Inset normal windows slightly for rounded corners / frame uncertainty.
    // Maximized windows generally have square edges.
    if (!IsZoomed(w)) {
        r.left += 2;
        r.top += 2;
        r.right -= 2;
        r.bottom -= 2;
    }
    result = rect(r);
    return valid(result);
}
struct Entry {
    HWND hwnd;
    bool opaque;
    Rect bounds;
};
struct Snapshot {
    std::vector<Entry> order;
    bool complete = false;
    void collect() {
        order.clear();
        complete = false;
        std::unordered_set<HWND> seen;
        HWND w = GetTopWindow(nullptr);
        // Bounded Z-order walk: abort if windows disappear/repeat or the list is too long.
        for (; w && order.size() < 512; w = GetWindow(w, GW_HWNDNEXT)) {
            if (!IsWindow(w) || !seen.insert(w).second) return;
            Rect r{};
            bool eligible = opaque_candidate(w, r);
            order.push_back({w, eligible, r});
        }
        complete = !w;
    }
    bool covered(HWND root, Rect area) const {
        if (!complete || !root) return false;
        std::vector<Rect> windows;
        for (const auto& e : order) {
            if (e.hwnd == root) return hidden(area, windows);
            if (e.opaque) windows.push_back(e.bounds);
        }
        return false; // host missing or changed: never infer coverage from unrelated windows
    }
};
inline bool covered(HWND wallpaper, RECT area) {
    if (!wallpaper || !IsWindow(wallpaper)) return false;
    struct Cached {
        HWND root;
        RECT area;
        bool value;
    };
    static Snapshot snapshot;
    static std::vector<Cached> cache;
    static Clock::time_point next{};
    auto now = Clock::now();
    if (now >= next) {
        snapshot.collect();
        cache.clear();
        next = now + std::chrono::milliseconds(250);
    }
    HWND root = GetAncestor(wallpaper, GA_ROOT);
    for (const auto& c : cache)
        if (c.root == root && EqualRect(&c.area, &area)) return c.value;
    bool value = snapshot.covered(root, rect(area));
    if (cache.size() < 64) cache.push_back({root, area, value});
    return value;
}
}

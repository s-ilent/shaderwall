#pragma once
#include <windows.h>
#include "cursor_policy.h"
namespace swparam {
// The high bit is current physical state; ignore the unreliable recent-press bit.
inline uint32_t pointer_buttons() noexcept {
    return ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1u : 0u) | ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 2u : 0u) | ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 4u : 0u);
}
inline PointerSample read_pointer() noexcept {
    POINT p{};
    if (!GetCursorPos(&p)) return {};
    const auto buttons = pointer_buttons();
    return {static_cast<int32_t>(p.x), static_cast<int32_t>(p.y), buttons, true};
}
inline Cursor desktop_cursor(const PointerSample& sample, const RECT& rect, uint32_t w, uint32_t h) noexcept {
    return monitor_cursor(sample, rect.left, rect.top, rect.right, rect.bottom, w, h);
}
inline Cursor window_cursor(HWND hwnd, uint32_t w, uint32_t h) noexcept {
    // A standalone preview only receives input while it is foreground and the
    // pointer is in its own client area. Never sample other windows' buttons.
    if (GetForegroundWindow() != hwnd) return {};
    RECT r{};
    POINT p{};
    if (!GetClientRect(hwnd, &r) || !GetCursorPos(&p) || !ScreenToClient(hwnd, &p)) return {};
    if (p.x < r.left || p.x >= r.right || p.y < r.top || p.y >= r.bottom) return {};
    const auto buttons = pointer_buttons();
    return cursor_at(p.x, p.y, r.left, r.top, r.right, r.bottom, w, h, buttons, true);
}
}

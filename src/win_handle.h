#pragma once
#include <windows.h>

namespace swwin {
// Owns ordinary CloseHandle resources only. Registry keys, windows, mutex
// ownership and mapped views have different release protocols.
struct Handle {
    HANDLE h = nullptr;
    explicit Handle(HANDLE value = nullptr) noexcept : h(value) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool valid() const noexcept { return h && h != INVALID_HANDLE_VALUE; }
    void reset(HANDLE value = nullptr) noexcept {
        if (h == value) return;
        if (valid()) CloseHandle(h);
        h = value;
    }
};
}

#pragma once
// Win32 console text output. Kept apart from utf8_path.h because including
// <windows.h> there would impose its min/max macros on every translation unit
// that touches a path.
//
// The application writes UTF-8 bytes; only the final Win32 call sees UTF-16.
// std::print routes a real console through WriteConsoleW and a redirected handle
// through UTF-8 bytes, so neither path depends on the console code page.
#include "utf8_path.h"
#include <windows.h>
#include <print>
#include <string>
#include <string_view>
namespace swcon {
// UTF-16 text from a Win32 API or a profile field back to UTF-8 application
// bytes. WC_ERR_INVALID_CHARS rejects a lone surrogate; a rejected string falls
// back to the lenient conversion so a malformed description still prints.
inline std::string narrow(std::wstring_view value) {
    if (value.empty()) return {};
    const int size = static_cast<int>(value.size());
    int need = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, nullptr, 0, nullptr, nullptr);
    if (need <= 0) need = WideCharToMultiByte(CP_UTF8, 0, value.data(), size, nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, value.data(), size, out.data(), need, nullptr, nullptr)) return {};
    return out;
}
}

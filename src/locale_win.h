#pragma once
#ifndef _WIN32
#error locale_win.h is Windows-specific
#endif
#include <windows.h>
#include <string>
#include <stdexcept>
#include <utility>
#include <string_view>
#include <vector>

namespace swlocale {
// MUI language names use BCP 47-style ASCII tags, not display names.
// Explicit language preference and fallback live in the portable host model.
inline std::vector<std::string> system_languages() {
    ULONG count = 0, size = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || !size || size > 32768)
        return {"en"};
    std::vector<wchar_t> buffer(size, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size) || size > buffer.size())
        return {"en"};
    std::vector<std::string> result;
    for (size_t offset = 0; offset < size && buffer[offset];) {
        size_t end = offset;
        while (end < size && buffer[end]) ++end;
        if (end == size) break;
        std::string tag;
        for (size_t i = offset; i < end; ++i) {
            const auto c = buffer[i];
            if (!((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-')) {
                tag.clear();
                break;
            }
            tag.push_back(static_cast<char>(c));
        }
        if (!tag.empty()) result.push_back(std::move(tag));
        offset = end + 1;
    }
    if (result.empty()) result.push_back("en");
    return result;
}
// Explicit UTF-8 conversion for native tray/dialog text, never the ANSI code page.
inline std::wstring native_text(std::string_view utf8) {
    if (utf8.empty()) return {};
    if (utf8.size() > 4u * 1024u * 1024u) throw std::runtime_error("Localised text exceeds size limit");
    const auto size = static_cast<int>(utf8.size());
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), size, nullptr, 0);
    if (!n) throw std::runtime_error("Invalid UTF-8 localised text");
    std::wstring result(static_cast<size_t>(n), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), size, result.data(), n) != n)
        throw std::runtime_error("Cannot convert localised text");
    return result;
}
}

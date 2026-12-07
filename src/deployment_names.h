#pragma once
#include <string_view>
namespace swdeploy {
inline constexpr wchar_t ascii_lower(wchar_t c) noexcept { return c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c; }
inline constexpr bool same_filename(std::wstring_view a, std::wstring_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
    return true;
}
inline constexpr const wchar_t* sibling(std::wstring_view self, std::wstring_view canonicalSelf, const wchar_t* canonical, const wchar_t* experiment) noexcept {
    return same_filename(self, canonicalSelf) ? canonical : experiment;
}
}

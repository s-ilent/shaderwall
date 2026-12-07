#pragma once
// Keep application strings as UTF-8 bytes; filesystem uses native paths.
#if defined(_MSC_VER) && !defined(__clang__)
static_assert(_MSVC_LANG > 202002L, "ShaderWall requires C++23 mode");
#else
static_assert(__cplusplus > 202002L, "ShaderWall requires C++23 mode");
#endif
#include <filesystem>
#include <string>
#include <string_view>
namespace swutf8 {
inline std::string bytes(std::u8string_view value) {
    if (value.empty()) return {};
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}
inline std::string path(const std::filesystem::path& value) { return bytes(value.u8string()); }
// A path in its generic form, for text another program parses. path() keeps the
// native separator, so a Windows caller that must emit forward slashes asks for
// this instead.
inline std::string generic(const std::filesystem::path& value) { return bytes(value.generic_u8string()); }
// UTF-8 bytes to the native path. A u8 path constructed from char8_t or from a
// std::u8string keeps the encoding explicit, which std::filesystem::u8path no
// longer is in C++20 and later.
inline std::filesystem::path widen(std::string_view value) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
}
}

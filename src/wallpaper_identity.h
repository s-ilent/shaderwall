#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <stdexcept>
namespace swidentity {
inline bool utf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        unsigned a = static_cast<unsigned char>(s[i++]);
        if (a < 0x80) {
            if (a < 32 || a == 127) return false;
            continue;
        }
        unsigned count = 0, cp = 0, min = 0;
        if (a >= 0xc2 && a <= 0xdf) {
            count = 1;
            cp = a & 31;
            min = 0x80;
        } else if (a >= 0xe0 && a <= 0xef) {
            count = 2;
            cp = a & 15;
            min = 0x800;
        } else if (a >= 0xf0 && a <= 0xf4) {
            count = 3;
            cp = a & 7;
            min = 0x10000;
        } else
            return false;
        if (count > s.size() - i) return false;
        while (count--) {
            unsigned b = static_cast<unsigned char>(s[i++]);
            if ((b & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (b & 63);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
inline constexpr std::string_view bundled_prefix = "bundled:";
inline constexpr size_t maxBundledId = 32;
inline bool bundled_id_valid(std::string_view id) {
    if (id.empty() || id.size() > maxBundledId) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
inline bool valid_guid(std::string_view s) {
    if (s.size() != 38 || s.front() != '{' || s.back() != '}') return false;
    for (size_t i = 1; i < 37; ++i) {
        char c = s[i];
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}
inline constexpr std::string_view libraryPrefix = "library:", filePrefix = "file:";

// File references are absolute, host-normalized UTF-8 locators, not identities
// that survive a move. Bundled/library references survive payload replacement.
inline bool absolute_file(std::string_view path) {
    const auto slash = [](char c) { return c == '/' || c == '\\'; };
    if (path.size() > 32768 || path.empty() || !swidentity::utf8(std::string(path))) return false;
    if (path.size() > 1 && path.front() == '/' && path[1] != '/') return true;
    if (path.size() > 2 && slash(path[0]) && slash(path[1])) return true;
    return path.size() > 3 && ((path[0] >= 'a' && path[0] <= 'z') || (path[0] >= 'A' && path[0] <= 'Z')) && path[1] == ':' && slash(path[2]);
}
inline bool valid_wallpaper(std::string_view ref) {
    if (ref.rfind(swidentity::bundled_prefix, 0) == 0) return swidentity::bundled_id_valid(ref.substr(swidentity::bundled_prefix.size()));
    if (ref.rfind(libraryPrefix, 0) == 0) return swidentity::valid_guid(ref.substr(libraryPrefix.size()));
    return ref.rfind(filePrefix, 0) == 0 && absolute_file(ref.substr(filePrefix.size()));
}
inline std::string guid_key(std::string_view id) {
    if (!swidentity::valid_guid(id)) throw std::runtime_error("Invalid personalization ID");
    std::string key(id);
    for (auto& c : key)
        if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
    return key;
}
inline std::string wallpaper_key(std::string_view ref) {
    if (!valid_wallpaper(ref)) throw std::runtime_error("Invalid personalization wallpaper reference");
    if (ref.rfind(libraryPrefix, 0) == 0) return std::string(libraryPrefix) + guid_key(ref.substr(libraryPrefix.size()));
    return std::string(ref);
}
}

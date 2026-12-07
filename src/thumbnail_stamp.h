#pragma once
// Editor-only thumbnail validity.
//
// A cached thumbnail is only valid for the exact bytes that produced it: a
// bundled wallpaper that ships new artwork must lose its old picture, or the
// gallery shows the previous version indefinitely. A modification time is not
// enough (an update can preserve mtime, and a timestamp changes without the
// bytes changing), so the stamp is a hash of the payload plus the policy that
// decides how it is rendered.
//
// The runtime never reads this: the stamp lives beside the thumbnail in the
// user's library, and only the settings editor computes or writes it.
#include "library_model.h"
#include "settings.h"
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
namespace swlibrary {
inline constexpr const char* thumbnailStampName = "thumbnail.sha";
// Bumping this invalidates every thumbnail once, which is correct after a change
// to how a thumbnail is rendered rather than to what it contains.
inline constexpr const char* thumbnailPolicy = "thumb-320x180-rgba8-v1";
// FNV-1a over the payload and the policy string. This is a change detector, not
// a security boundary; a collision only costs one unnecessary re-render.
inline uint64_t content_hash(const std::string& bytes, const std::string& policy) {
    uint64_t hash = 1469598103934665603ull;
    const auto mix = [&hash](const char* data, size_t size) {
        for (size_t i = 0; i < size; ++i) {
            hash ^= static_cast<unsigned char>(data[i]);
            hash *= 1099511628211ull;
        }
        hash ^= '|';
        hash *= 1099511628211ull;
    };
    const std::string length = std::to_string(bytes.size());
    mix(length.data(), length.size());
    mix(policy.data(), policy.size());
    mix(bytes.data(), bytes.size());
    return hash;
}
inline std::string stamp_text(uint64_t hash) {
    std::ostringstream out;
    out << std::hex << std::noshowbase << std::setfill('0') << std::setw(16) << hash << '\n';
    return out.str();
}
// Empty when the payload cannot be read: an unreadable payload has no valid
// thumbnail, and the caller re-renders (then reports the real failure).
inline std::string current_stamp(const fs::path& payload, const std::string& policy = thumbnailPolicy) {
    std::error_code ec;
    const auto size = fs::file_size(payload, ec);
    if (ec || size > maxSource) return {};
    try {
        return stamp_text(content_hash(read(payload, maxSource), policy));
    } catch (const std::exception&) {
        return {};
    }
}
// True only when a complete thumbnail and a stamp naming these exact bytes both
// exist. A missing stamp is stale, so the first run after this change re-renders
// each entry once and writes one stamp. Entries whose shader did not change keep
// their picture; the whole library is never regenerated on an update.
inline bool thumbnail_current(const fs::path& folder, const std::string& policy = thumbnailPolicy) {
    if (!has_thumbnail(folder)) return false;
    std::string id;
    fs::path payload;
    if (linked(folder) && linked_id(folder, id))
        return false; // the caller resolves the catalogue payload and stamps it
    payload = payload_file(folder);
    if (payload.empty()) return false;
    const auto expected = current_stamp(payload, policy);
    if (expected.empty()) return false;
    try {
        return read(folder / thumbnailStampName, 32) == expected;
    } catch (const std::exception&) {
        return false;
    }
}
// Written after a successful capture, so a crash between the two leaves the old
// stamp in place and the entry is simply regenerated next time. The bytes are
// returned rather than written here: this header stays portable, and the editor
// already owns the atomic-write helper.
inline std::string stamp_for(const fs::path& payload, const std::string& policy = thumbnailPolicy) { return current_stamp(payload, policy); }
}

#pragma once
#include "playlist.h"
#include "utf8_path.h"

namespace swplaylist {
// The version-1/2 profile reader calls this after old inheritance has been
// resolved, using the original profile directory. No file has to exist yet.
// known_asset optionally maps a legacy resolved path to its Library identity.
// The empty assignment still follows the shipped default for the display mode.
template <class KnownAsset>
inline Playlist migrate_legacy(const std::string& shader, const swparam::Overrides& parameters,
    const std::filesystem::path& profile, KnownAsset known_asset) {
    std::string wallpaper;
    if (shader.empty())
        wallpaper = swselection::defaultWallpaper;
    else if (shader.rfind(swidentity::bundled_prefix, 0) == 0)
        wallpaper = shader;
    else {
        auto path = swutf8::widen(shader);
        if (!path.is_absolute()) path = std::filesystem::absolute(profile.parent_path() / path);
        path = path.lexically_normal();
        auto known = known_asset(path);
        wallpaper = known ? *known : std::string(swidentity::filePrefix) + swutf8::path(path);
    }
    // Start from an explicitly empty list: the default-constructed Playlist is
    // already the single follow-catalogue assignment, and pushing onto it would
    // duplicate the occurrence ID.
    Playlist result{Order::Sequential, Duration{std::chrono::minutes(30)}, {}};
    result.items.push_back({"wallpaper-1", {std::move(wallpaper), {}}, {}, {}, parameters});
    validate(result);
    return result;
}
}

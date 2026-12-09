#pragma once
#include "library_model.h"
#include "wallpaper_selection.h"
namespace swselection {
namespace fs = std::filesystem;
struct Asset {
    std::string identity;
    fs::path payload;
};
inline std::optional<Asset> resolve_asset(std::string_view reference, const fs::path& libraryRoot,
    const swdefaults::Config& catalog, const fs::path& exe, bool hdr) {
    try {
        std::string identity(reference);
        fs::path payload;
        if (reference == defaultWallpaper) identity = std::string(swidentity::bundled_prefix) + catalog.default_id(hdr);
        if (swsettings::is_bundled(identity)) {
            payload = swdefaults::find(catalog, swsettings::bundled_id(identity), exe);
        } else if (reference.starts_with(swidentity::libraryPrefix)) {
            auto key = swidentity::guid_key(reference.substr(swidentity::libraryPrefix.size()));
            auto folder = libraryRoot / swutf8::widen(key);
            if (!fs::is_directory(fs::symlink_status(folder))) return {};
            auto entry = swlibrary::entry(folder, catalog, exe);
            payload = entry.payload;
            identity = entry.bundledId.empty() ? std::string(swidentity::libraryPrefix) + key : std::string(swidentity::bundled_prefix) + entry.bundledId;
        } else if (reference.starts_with(swidentity::filePrefix) && swidentity::valid_wallpaper(reference)) {
            payload = swutf8::widen(reference.substr(swidentity::filePrefix.size()));
        } else
            return {};
        if (payload.empty() || !fs::is_regular_file(payload)) return {};
        return Asset{std::move(identity), fs::absolute(payload).lexically_normal()};
    } catch (const std::exception&) {
        return {};
    }
}
inline std::string reference_for(const swlibrary::Entry& entry) {
    if (!entry.bundledId.empty()) return std::string(swidentity::bundled_prefix) + entry.bundledId;
    auto id = swutf8::path(entry.folder.filename());
    if (swidentity::valid_guid(id)) return std::string(swidentity::libraryPrefix) + swidentity::guid_key(id);
    return std::string(swidentity::filePrefix) + swutf8::path(fs::absolute(entry.payload).lexically_normal());
}
}

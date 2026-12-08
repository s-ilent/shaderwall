#pragma once
// Persistent user presets, shared by the editor and playback resolver.
#include "parameter_presets.h"
#include "wallpaper_identity.h"
#include <string_view>
namespace swpersonal {
inline constexpr size_t maxRecords = 2048, maxBytes = 4u * 1024u * 1024u;
// Compatibility names; the identity implementation belongs to the shared layer.
using swidentity::absolute_file;
using swidentity::filePrefix;
using swidentity::guid_key;
using swidentity::libraryPrefix;
using swidentity::valid_wallpaper;
using swidentity::wallpaper_key;
struct UserPreset {
    std::string id, wallpaper;
    swparam::Preset preset;
};
struct Store {
    std::vector<UserPreset> presets;
};
inline void validate(const UserPreset& p) {
    (void)guid_key(p.id);
    (void)wallpaper_key(p.wallpaper);
    swparam::validate_preset(p.preset);
}
inline void validate(const Store& s) {
    if (s.presets.size() > maxRecords) throw std::runtime_error("Too many personalization records");
    std::set<std::string> ids;
    for (const auto& p : s.presets) {
        validate(p);
        if (!ids.insert(guid_key(p.id)).second) throw std::runtime_error("Duplicate personalization ID");
    }
}
inline const UserPreset* find(const std::vector<UserPreset>& records, std::string_view id) {
    const auto key = guid_key(id);
    for (const auto& r : records)
        if (guid_key(r.id) == key) return &r;
    return nullptr;
}
inline UserPreset capture_user_preset(std::string id, std::string wallpaper, const swparam::Schema& schema, const swparam::Overrides& current, const std::string& label, bool schemaKnown) {
    UserPreset p{std::move(id), std::move(wallpaper), swparam::capture_preset(schema, current, label, schemaKnown)};
    validate(p);
    return p;
}
inline swparam::Overrides apply_user_preset(const UserPreset& p, std::string_view wallpaper, const swparam::Schema& schema, const swparam::Overrides& current, bool schemaKnown) {
    validate(p);
    if (wallpaper_key(p.wallpaper) != wallpaper_key(wallpaper)) throw std::runtime_error("Preset belongs to another wallpaper");
    return swparam::apply_preset(schema, current, p.preset, schemaKnown);
}
}

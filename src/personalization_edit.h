#pragma once
#include "personalization_model.h"
#include "parameter_migration.h"
namespace swpersonal {
// Return a candidate draft and diagnostics without changing the stored preset.
struct PresetApplication {
    swparam::Overrides values;
    swparam::Reconciliation migration;
};
inline PresetApplication preview_preset(const UserPreset& preset, std::string_view wallpaper, const swparam::Schema& schema, const swparam::Overrides& current, bool schemaKnown) {
    validate(preset);
    if (!schemaKnown) throw std::runtime_error("Shader parameter schema unavailable");
    if (wallpaper_key(preset.wallpaper) != wallpaper_key(wallpaper)) throw std::runtime_error("Preset belongs to another wallpaper");
    auto migration = swparam::reconcile(schema, preset.preset.values, true);
    if (!preset.preset.values.empty() && migration.values.empty()) throw std::runtime_error("No saved preset parameters are compatible with this shader");
    auto candidate = preset;
    candidate.preset.values = migration.values;
    auto values = apply_user_preset(candidate, wallpaper, schema, current, true);
    return {std::move(values), std::move(migration)};
}
inline UserPreset& require_preset(Store& store, std::string_view id, std::string_view wallpaper) {
    const auto key = guid_key(id), asset = wallpaper_key(wallpaper);
    for (auto& p : store.presets)
        if (guid_key(p.id) == key && wallpaper_key(p.wallpaper) == asset) return p;
    throw std::runtime_error("User preset is no longer available for this wallpaper");
}
// All editing operations return a validated candidate. Publish it only after
// the persistence adapter succeeds. IDs, not editable labels, select records.
inline Store add_preset(Store store, UserPreset preset) {
    store.presets.push_back(std::move(preset));
    validate(store);
    return store;
}
inline Store rename_preset(Store store, std::string_view id, std::string_view wallpaper, std::string label) {
    require_preset(store, id, wallpaper).preset.label = std::move(label);
    validate(store);
    return store;
}
inline Store duplicate_preset(Store store, std::string_view id, std::string_view wallpaper, std::string newId, std::string label) {
    auto copy = require_preset(store, id, wallpaper);
    copy.id = std::move(newId);
    copy.preset.label = std::move(label);
    return add_preset(std::move(store), std::move(copy));
}
inline Store replace_preset(Store store, std::string_view id, std::string_view wallpaper, const swparam::Schema& schema, const swparam::Overrides& current, bool schemaKnown) {
    auto& p = require_preset(store, id, wallpaper);
    p.preset = swparam::capture_preset(schema, current, p.preset.label, schemaKnown);
    validate(store);
    return store;
}
inline Store delete_preset(Store store, std::string_view id, std::string_view wallpaper) {
    const auto& p = require_preset(store, id, wallpaper);
    const auto index = &p - store.presets.data();
    store.presets.erase(store.presets.begin() + index);
    validate(store);
    return store;
}
}

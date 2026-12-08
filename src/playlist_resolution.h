#pragma once
#include "playlist.h"
#include "personalization_model.h"
#include "parameter_migration.h"

namespace swplaylist {
// Asset lookup is shared with the fixed assignment/Library resolver. This
// function receives the concrete identity and the schema it resolved; it
// never scans the Library, reads files or consults the preceding wallpaper.
enum class ResolutionProblem { SchemaUnavailable,
    PresetStoreUnavailable,
    MissingPreset,
    WrongWallpaper,
    IncompatiblePreset };
struct ResolutionError : std::runtime_error {
    ResolutionProblem problem;
    ResolutionError(ResolutionProblem reason, const char* message) : std::runtime_error(message), problem(reason) {}
};
struct ResolvedValues {
    swparam::Overrides values;
    swparam::Reconciliation presetMigration, localMigration;
};
// same_asset resolves aliases (e.g. an adopted Library GUID -> bundled ID).
// It must compare concrete asset identities, not filenames or titles.
template <class SameAsset>
inline ResolvedValues resolve_parameters(const Entry& entry, std::string_view concreteWallpaper,
    const swparam::Schema* schema, const swpersonal::Store* store, SameAsset same_asset) {
    swselection::validate(entry.selection, swparam::label_valid);
    swparam::validate_overrides(entry.parameters);
    (void)swidentity::wallpaper_key(concreteWallpaper);
    if (!schema) throw ResolutionError(ResolutionProblem::SchemaUnavailable, "Wallpaper parameter schema unavailable");
    if (entry.selection.wallpaper != swselection::defaultWallpaper && !same_asset(entry.selection.wallpaper, concreteWallpaper))
        throw ResolutionError(ResolutionProblem::WrongWallpaper, "Resolved wallpaper identity mismatch");
    const auto& ref = entry.selection.preset;
    const swparam::Preset* preset = nullptr;
    switch (ref.kind) {
    case swselection::PresetKind::Default: break;
    case swselection::PresetKind::Authored:
        for (const auto& p : schema->presets)
            if (p.label == ref.key) {
                preset = &p;
                break;
            }
        if (!preset) throw ResolutionError(ResolutionProblem::MissingPreset, "Authored preset not found");
        break;
    case swselection::PresetKind::User: {
        if (!store) throw ResolutionError(ResolutionProblem::PresetStoreUnavailable, "User preset store unavailable");
        const auto* record = swpersonal::find(store->presets, ref.key);
        if (!record) throw ResolutionError(ResolutionProblem::MissingPreset, "User preset not found");
        if (!same_asset(record->wallpaper, concreteWallpaper)) throw ResolutionError(ResolutionProblem::WrongWallpaper, "Preset belongs to another wallpaper");
        preset = &record->preset;
        break;
    }
    }
    ResolvedValues result;
    // An empty override set means authored defaults in the renderer. Applying
    // a preset here is intentionally different from applying it to a UI draft.
    if (preset) {
        swparam::validate_preset(*preset);
        result.presetMigration = swparam::reconcile(*schema, preset->values);
        if (!preset->values.empty() && result.presetMigration.values.empty())
            throw ResolutionError(ResolutionProblem::IncompatiblePreset, "No saved preset values remain compatible");
        result.values = swparam::apply_preset(*schema, {}, {preset->label, result.presetMigration.values}, true);
    }
    result.localMigration = swparam::reconcile(*schema, entry.parameters);
    if (!result.localMigration.values.empty())
        result.values = swparam::apply_preset(*schema, result.values, {"Local overrides", result.localMigration.values}, true);
    return result;
}
}

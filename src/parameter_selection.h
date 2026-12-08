#pragma once
// The assignment-authoring model the parameter controls draw. No UI dependency:
// the merge rule is exercised by a portable suite, and the editor, the playlist
// resolver and the saver all apply presets through the same two functions here.
#include "parameter_presets.h"
#include <algorithm>
#include <string>
#include <string_view>

namespace swui {
// What the user chose on top of the authored defaults. An assignment keeps two
// things apart: the named preset it follows, and the values edited locally on
// this assignment. Selecting a preset replaces the base appearance without
// discarding the local edits, and a local value that happens to equal the
// authored default stays local rather than collapsing into "unspecified".
struct ParameterSelection {
    swparam::Overrides local;
    std::string preset; // authored label; empty follows the authored defaults
};

inline bool is_local(const ParameterSelection& selection, std::string_view key) {
    return std::any_of(selection.local.begin(), selection.local.end(), [&](const auto& v) { return v.first == key; });
}

// The authored preset this selection names, or null when it names none or the
// shader no longer declares it. A stale label deliberately resolves to the
// defaults instead of throwing: the editor must still draw an assignment whose
// catalogue changed, and the stored label is preserved for a later restore.
inline const swparam::Preset* base_preset(const swparam::Schema& schema, const ParameterSelection& selection) {
    if (selection.preset.empty()) return nullptr;
    for (const auto& p : schema.presets)
        if (p.label == selection.preset) return &p;
    return nullptr;
}

// The appearance a selection describes, with local edits applied on top. A
// preset with no local edit resolves to its declared values, including the ones
// that equal the authored defaults.
inline swparam::Overrides resolved(const swparam::Schema& schema, const ParameterSelection& selection) {
    const auto* base = base_preset(schema, selection);
    // apply_preset is the only place preset values are merged, so the editor, the
    // playlist resolver and the saver cannot disagree about what a preset means.
    // A preset carries a label because the shared rule validates one; the label
    // is not stored anywhere for this call.
    auto values = swparam::apply_preset(schema, {}, base ? *base : swparam::Preset{"Authored defaults", {}}, true);
    if (selection.local.empty()) return values;
    // Local edits are merged with the same rule but carry no preset label, and
    // an empty label is not a valid preset declaration. Apply them directly.
    for (const auto& entry : selection.local) {
        const auto& parameter = swparam::require_parameter(schema, entry.first);
        auto normalized = swparam::preset_value(parameter, entry.second);
        auto it = std::find_if(values.begin(), values.end(), [&](const auto& v) { return v.first == entry.first; });
        if (it == values.end())
            values.emplace_back(entry.first, std::move(normalized));
        else
            it->second = std::move(normalized);
    }
    swparam::validate_overrides(values);
    return values;
}

// Apply the newly selected preset's explicit keys, and preserve other values.
// This is an authoring operation, unlike starting a playback occurrence from defaults.
inline void choose_preset(const swparam::Schema& schema, ParameterSelection& selection, const std::string& label) {
    if (selection.preset == label) return;
    auto current = resolved(schema, selection);
    auto next = ParameterSelection{{}, label};
    if (!label.empty()) {
        const auto* preset = base_preset(schema, next);
        if (!preset) throw std::runtime_error("Missing authored preset");
        next.local = swparam::locals_after_preset(schema, current, selection.local, preset->values);
    }
    selection = std::move(next);
}

// A local edit always records the value, even when it equals the authored default
// or the preset's own value. edit_override() drops defaults on purpose for sparse
// profile storage, which is exactly the behaviour an explicit local edit must not
// have: recording it is what makes "this differs from the preset" expressible.
inline void edit_local(const swparam::Parameter& p, ParameterSelection& selection, const swparam::Value& value) {
    if (!swparam::valid(p, value)) throw std::runtime_error("Invalid shader parameter value: " + p.key);
    auto it = std::find_if(selection.local.begin(), selection.local.end(), [&](const auto& v) { return v.first == p.key; });
    if (it != selection.local.end()) {
        it->second = value;
        return;
    }
    if (selection.local.size() >= swparam::maxParams) throw std::runtime_error("Too many shader parameter overrides");
    selection.local.emplace_back(p.key, value);
}

// Drop one local edit so the preset's value shows through again.
inline void reset_local(ParameterSelection& selection, std::string_view key) {
    auto it = std::find_if(selection.local.begin(), selection.local.end(), [&](const auto& v) { return v.first == key; });
    if (it != selection.local.end()) selection.local.erase(it);
}
inline void reset_local(ParameterSelection& selection) { selection.local.clear(); }
inline bool has_local(const ParameterSelection& selection) { return !selection.local.empty(); }

// The single flattened appearance a caller that only understands overrides needs.
inline swparam::Overrides flatten(const swparam::Schema& schema, const ParameterSelection& selection) {
    return resolved(schema, selection);
}

// Read a resolved value by key, falling back to the authored default.
inline swparam::Value read_value(const swparam::Schema& schema, const swparam::Overrides& values, std::string_view key) {
    for (const auto& entry : values)
        if (entry.first == key) return entry.second;
    for (const auto& p : schema.parameters)
        if (p.key == key) return p.initial;
    throw std::runtime_error("Unknown shader parameter: " + std::string(key));
}

// Import a stored override set as local edits, preserving its sparsity. Stored
// values are not silently expanded: the profile said what it said.
inline ParameterSelection import_selection(const swparam::Schema& schema, const swparam::Overrides& values, std::string label = {}) {
    (void)schema;
    ParameterSelection selection;
    selection.preset = std::move(label);
    selection.local = values;
    return selection;
}
}

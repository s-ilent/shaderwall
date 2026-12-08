#pragma once
// A preset is a named collection of values, not a distinct application mode.
#include "parameter_profile.h"
namespace swparam {
inline const Parameter& require_parameter(const Schema& schema, const std::string& key) {
    const auto it = std::find_if(schema.parameters.begin(), schema.parameters.end(), [&](const Parameter& p) { return p.key == key; });
    if (it == schema.parameters.end()) throw std::runtime_error("Unknown preset parameter: " + key);
    return *it;
}

// Persist enum meanings rather than ordinals. Default-valued fields must not
// pass through edit_override(), which intentionally removes sparse defaults.
inline Value preset_value(const Parameter& p, const Value& value) {
    if (!valid(p, value)) throw std::runtime_error("Invalid preset parameter: " + p.key);
    if (p.kind == Kind::Enum) {
        int32_t index = 0;
        if (!numeric(p, value, index) || index < 0 || static_cast<size_t>(index) >= p.options.size()) throw std::runtime_error("Invalid preset enum: " + p.key);
        return p.options[static_cast<size_t>(index)];
    }
    return value;
}

inline void validate_preset(const Preset& preset) {
    if (!label_valid(preset.label)) throw std::runtime_error("Invalid preset label");
    validate_overrides(preset.values);
}

// Save the actual appearance, including values equal to the authored defaults.
inline Preset capture_preset(const Schema& schema, const Overrides& current, const std::string& label, bool schema_known) {
    if (!schema_known || schema.parameters.empty() || schema.parameters.size() > maxParams) throw std::runtime_error("No usable shader parameter schema for preset");
    validate_overrides(current);
    for (const auto& [key, value] : current) (void)preset_value(require_parameter(schema, key), value);
    Preset result{label, {}};
    for (const auto& p : schema.parameters) result.values.emplace_back(p.key, preset_value(p, current_value(p, current)));
    validate_preset(result);
    return result;
}

// Local values needed after selecting a new base. Supplied keys follow the
// newly chosen preset; unaffected values preserve the current appearance.
inline Overrides locals_after_preset(const Schema& schema, const Overrides& current,
    const Overrides& oldLocal, const Overrides& base) {
    Overrides result;
    for (const auto& p : schema.parameters) {
        const auto contains = [&](const Overrides& values) {
            return std::any_of(values.begin(), values.end(), [&](const auto& item) { return item.first == p.key; });
        };
        if (contains(base)) continue;
        const auto value = current_value(p, current);
        if (contains(oldLocal) || !equals_default(p, value)) result.emplace_back(p.key, preset_value(p, value));
    }
    return result;
}

// Legacy authored metadata is sparse relative to defaults, not a patch.
// Compatibility for legacy full-appearance UI only; do not use for new playlist resolution.
// Do not call this on user presets or on already normalized preset records.
inline Preset expand_authored_preset(const Schema& schema, const Preset& authored, bool schema_known) {
    return capture_preset(schema, authored.values, authored.label, schema_known);
}

// One application rule for all normalized presets: set listed keys, leave
// everything else alone. The host resolves the wallpaper identity and handles
// schema migration explicitly. Never mutate the caller's draft or stored preset.
inline Overrides apply_preset(const Schema& schema, const Overrides& current, const Preset& preset, bool schema_known) {
    if (!schema_known || schema.parameters.size() > maxParams) throw std::runtime_error("Shader parameter schema unavailable");
    validate_preset(preset);
    validate_overrides(current);
    auto result = current;
    for (const auto& entry : preset.values) {
        const auto& key = entry.first;
        auto normalized = preset_value(require_parameter(schema, key), entry.second);
        auto it = std::find_if(result.begin(), result.end(), [&](const auto& item) { return item.first == key; });
        if (it == result.end())
            result.emplace_back(key, std::move(normalized));
        else
            it->second = std::move(normalized);
    }
    validate_overrides(result);
    for (const auto& [key, value] : result) (void)preset_value(require_parameter(schema, key), value);
    return result;
}
}

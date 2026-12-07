#pragma once
#include "shader_parameters.h"
#include <algorithm>
#include <set>
namespace swparam {
// Profiles preserve declared scalar types. Normalization is independent of the
// shader so disconnected displays and missing source files can still be loaded.
inline void validate_overrides(const Overrides& values) {
    if (values.size() > maxParams) throw std::runtime_error("Too many shader parameter overrides");
    std::set<std::string> keys;
    for (const auto& [key, value] : values) {
        if (!identifier(key) || !keys.insert(key).second) throw std::runtime_error("Invalid or duplicate shader parameter key: " + key);
        if (auto v = std::get_if<float>(&value); v && !std::isfinite(*v)) throw std::runtime_error("Nonfinite shader parameter: " + key);
        // A label is an enum option name; bound it so a profile cannot carry an
        // unbounded string through the parameter path.
        if (const auto* name = std::get_if<std::string>(&value); name && !label_valid(*name))
            throw std::runtime_error("Invalid shader parameter label value: " + key);
        if (auto v = std::get_if<Color>(&value))
            for (auto c : *v)
                if (!std::isfinite(c) || c < 0 || c > 1) throw std::runtime_error("Invalid shader colour: " + key);
    }
}
inline bool same_overrides(const Overrides& a, const Overrides& b) {
    if (a.size() != b.size()) return false;
    // Compare a bounded multiset, even for invalid drafts; equality must be
    // symmetric and must not throw merely because a draft is invalid.
    if (a.size() > maxParams) return a == b;
    std::array<bool, maxParams> matched{};
    for (const auto& item : a) {
        size_t i = 0;
        while (i < b.size() && (matched[i] || b[i] != item)) ++i;
        if (i == b.size()) return false;
        matched[i] = true;
    }
    return true;
}
inline Value current_value(const Parameter& p, const Overrides& values) {
    for (const auto& v : values)
        if (v.first == p.key) return v.second;
    return p.initial;
}
// True when a stored value is indistinguishable from the authored default. A
// label is compared by the option it names, not by the text.
inline bool equals_default(const Parameter& p, const Value& value) {
    if (const auto* name = std::get_if<std::string>(&value)) {
        if (p.kind != Kind::Enum) return false;
        const auto index = option_index(p, *name);
        int32_t initial = 0;
        return index >= 0 && numeric(p, p.initial, initial) && index == initial;
    }
    return value == p.initial;
}
inline void edit_override(Overrides& values, const Parameter& p, const Value& value) {
    if (!valid(p, value)) throw std::runtime_error("Invalid shader parameter value: " + p.key);
    auto it = std::find_if(values.begin(), values.end(), [&](const auto& v) { return v.first == p.key; });
    if (equals_default(p, value)) {
        if (it != values.end()) values.erase(it);
    } else if (it != values.end())
        it->second = value;
    else {
        if (values.size() >= maxParams) throw std::runtime_error("Too many shader parameter overrides");
        values.emplace_back(p.key, value);
    }
}
}

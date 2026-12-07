#pragma once
// Overrides authored against an older shader schema, reconciled against the one
// this install ships. A linked wallpaper's parameter declarations change
// independently of the saved profiles that name it, so a stale override has to
// be repaired rather than allowed to make the wallpaper unloadable.
//
// Portable and editor-only: no Windows, renderer or ImGui dependency, and no
// filesystem access. The caller supplies a schema it has already read.
#include "shader_parameters.h"
#include "parameter_profile.h"
#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>
namespace swparam {
// What a reconciliation did, so the editor can report a change instead of
// silently rewriting a user's settings.
struct Reconciliation {
    Overrides values;
    std::vector<std::string> dropped; // parameters the shader no longer declares
    std::vector<std::string> retyped; // kept, but the declared type changed
    std::vector<std::string> clamped; // kept, moved into the new range
    bool changed() const noexcept { return !dropped.empty() || !retyped.empty() || !clamped.empty(); }
};

namespace detail {
// Best-effort conversion to a declared type. Same-kind keeps the value
// unchanged; cross-kind is only attempted where the mapping is unambiguous.
inline bool convert(const Value& from, Kind to, Value& out) noexcept {
    if (const auto* f = std::get_if<float>(&from)) {
        switch (to) {
        case Kind::Float: out = *f; return true;
        case Kind::Int:
            // Truncation is undefined for NaN, infinities and magnitudes int32_t
            // cannot hold. Such a value has no integer form the user chose, so it
            // takes clamp_to's "cannot represent" path and is dropped rather than
            // clamped onto a bound. 2^31 is the first float whose truncation no
            // longer fits; INT32_MAX rounds up to it in binary32.
            if (!std::isfinite(*f) || *f < -2147483648.0f || *f >= 2147483648.0f) return false;
            out = static_cast<int32_t>(*f);
            return true;
        default: return false;
        }
    }
    if (const auto* i = std::get_if<int32_t>(&from)) {
        switch (to) {
        case Kind::Float: out = static_cast<float>(*i); return true;
        case Kind::Int:
        case Kind::Enum: out = *i; return true;
        default: return false;
        }
    }
    return false;
}
// Move a value into the declared domain. Returns false when it cannot represent
// the value at all, which is a dropped override rather than a clamped one.
inline bool clamp_to(const Parameter& p, Value& value, bool& clamped) noexcept {
    clamped = false;
    if (p.kind == Kind::Float) {
        auto* f = std::get_if<float>(&value);
        if (!f || !std::isfinite(*f)) return false;
        const float lo = std::get<float>(p.minimum), hi = std::get<float>(p.maximum);
        if (*f < lo || *f > hi) {
            *f = std::clamp(*f, lo, hi);
            clamped = true;
        }
        return true;
    }
    if (p.kind == Kind::Int || p.kind == Kind::Enum) {
        auto* i = std::get_if<int32_t>(&value);
        if (!i) return false;
        const int32_t lo = std::get<int32_t>(p.minimum), hi = std::get<int32_t>(p.maximum);
        if (*i < lo || *i > hi) {
            *i = std::clamp(*i, lo, hi);
            clamped = true;
        }
        return true;
    }
    if (p.kind == Kind::Bool) {
        if (!std::holds_alternative<bool>(value)) return false;
        return true;
    }
    if (p.kind == Kind::Color) {
        auto* c = std::get_if<Color>(&value);
        if (!c) return false;
        for (auto& channel : *c) {
            if (!std::isfinite(channel)) return false;
            const float moved = std::clamp(channel, 0.f, 1.f);
            if (moved != channel) {
                channel = moved;
                clamped = true;
            }
        }
        return true;
    }
    return false;
}
}
// Declared parameters that no saved override mentions keep their authored
// default, so an added parameter needs no migration. An override naming a
// parameter the shader dropped, or carrying a type it cannot represent, is
// removed rather than allowed to fail pack_overrides.
// `schema_known` is false when the shader could not be resolved or read at all.
// That is not the same as a shader that declares no parameters: an unknown
// schema must leave every saved override exactly as written, or opening a
// profile whose shader is temporarily unavailable would delete its values.
inline Reconciliation reconcile(const Schema& schema, const Overrides& saved, bool schema_known = true) {
    Reconciliation result;
    if (!schema_known) {
        result.values = saved;
        return result;
    }
    std::set<std::string> seen;
    for (const auto& entry : saved) {
        const std::string& key = entry.first;
        const Value& value = entry.second;
        if (!identifier(key) || !seen.insert(key).second) continue;
        const auto it = std::find_if(schema.parameters.begin(), schema.parameters.end(), [&key](const Parameter& p) { return p.key == key; });
        if (it == schema.parameters.end()) {
            result.dropped.push_back(key);
            continue;
        }
        Value converted;
        bool retyped = false;
        // An enum label keeps its meaning: it resolves to whatever index the
        // shader declares for that option now. An index is only an ordinal and
        // cannot express meaning, which is the documented legacy limitation.
        if (const auto* name = std::get_if<std::string>(&value)) {
            if (it->kind != Kind::Enum) {
                result.dropped.push_back(key);
                continue;
            }
            const auto index = option_index(*it, *name);
            if (index < 0) {
                // The option no longer exists; keep nothing rather than guess.
                result.dropped.push_back(key);
                continue;
            }
            // The label names a declared option, so the resolved index is in range
            // by construction and needs no clamping.
            converted = *name;
            result.values.emplace_back(key, std::move(converted));
            continue;
        }
        if (!valid(*it, value)) {
            if (!detail::convert(value, it->kind, converted)) {
                result.dropped.push_back(key);
                continue;
            }
            retyped = true;
        } else
            converted = value;
        bool clamped = false;
        if (!detail::clamp_to(*it, converted, clamped)) {
            result.dropped.push_back(key);
            continue;
        }
        if (retyped) result.retyped.push_back(key);
        if (clamped) result.clamped.push_back(key);
        // An explicit override is kept even when it happens to equal the current
        // default. The default may change in a later release, and dropping the
        // value here would silently make the user's choice follow that change.
        result.values.emplace_back(key, std::move(converted));
    }
    // Sparse overrides only, and never more than the wire format allows.
    if (result.values.size() > maxParams) result.values.resize(maxParams);
    return result;
}
}

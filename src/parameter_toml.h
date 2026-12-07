#pragma once
#include "parameter_profile.h"
#include "config_toml.h"
namespace swparam {
inline float profile_float(const toml::node& n, std::string_view key) {
    const double value = swconfig::number(n, key);
    if (value < -std::numeric_limits<float>::max() || value > std::numeric_limits<float>::max()) throw std::runtime_error("Shader parameter float out of range: " + std::string(key));
    return static_cast<float>(value);
}
inline Overrides read_overrides(const toml::node& n) {
    const auto* table = n.as_table();
    if (!table || table->size() > maxParams) throw std::runtime_error("parameters must be a table of at most 16 values");
    Overrides result;
    for (const auto& [key, node] : *table) {
        Value v;
        if (node.is_boolean())
            v = swconfig::exact<bool>(node, key.str());
        else if (node.is_integer()) {
            const auto x = swconfig::exact<int64_t>(node, key.str());
            if (x < INT32_MIN || x > INT32_MAX) throw std::runtime_error("Shader parameter integer out of range");
            v = static_cast<int32_t>(x);
        } else if (node.is_string())
            v = swconfig::exact<std::string>(node, key.str());
        else if (node.is_floating_point())
            v = profile_float(node, key.str());
        else if (const auto* a = node.as_array(); a && a->size() == 3) {
            Color c{};
            for (size_t i = 0; i < c.size(); ++i) c[i] = profile_float((*a)[i], key.str());
            v = c;
        } else
            throw std::runtime_error("Unsupported shader parameter value: " + std::string(key.str()));
        result.emplace_back(std::string(key.str()), v);
    }
    validate_overrides(result);
    return result;
}
inline toml::table write_overrides(const Overrides& values) {
    validate_overrides(values);
    toml::table t;
    for (const auto& [key, value] : values) {
        if (const auto* x = std::get_if<float>(&value))
            t.insert(key, static_cast<double>(*x));
        else if (const auto* x = std::get_if<int32_t>(&value))
            t.insert(key, static_cast<int64_t>(*x));
        else if (const auto* x = std::get_if<bool>(&value))
            t.insert(key, *x);
        else if (const auto* name = std::get_if<std::string>(&value))
            t.insert(key, *name);
        else {
            toml::array a;
            for (auto c : std::get<Color>(value)) a.push_back(static_cast<double>(c));
            t.insert(key, std::move(a));
        }
    }
    return t;
}
}

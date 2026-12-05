#pragma once
// Shared, bounded TOML syntax and typed access. Application schemas live in their models.
#include "../third_party/tomlplusplus/toml.hpp"
#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
namespace swconfig {
inline toml::table parse(const std::string& bytes, size_t limit) {
    if (bytes.size() > limit) throw std::runtime_error("Configuration exceeds size limit");
    try {
        return toml::parse(std::string_view(bytes));
    } catch (const toml::parse_error& e) {
        throw std::runtime_error(std::string("Invalid TOML: ") + std::string(e.description()));
    }
}
inline std::string serialize(const toml::table& table, size_t limit) {
    std::ostringstream out;
    out << toml::toml_formatter{table} << '\n';
    auto bytes = out.str();
    if (bytes.size() > limit) throw std::runtime_error("Configuration exceeds size limit");
    return bytes;
}
template <class T>
inline T exact(const toml::node& n, std::string_view key) {
    if (auto v = n.value_exact<T>()) return *v;
    throw std::runtime_error("Invalid TOML type for " + std::string(key));
}
inline double number(const toml::node& n, std::string_view key) {
    double x;
    if (n.is_integer())
        x = static_cast<double>(exact<int64_t>(n, key));
    else
        x = exact<double>(n, key);
    if (!std::isfinite(x)) throw std::runtime_error("Non-finite number for " + std::string(key));
    return x;
}
inline const toml::node& required(const toml::table& t, std::string_view key) {
    if (const auto* n = t.get(key)) return *n;
    throw std::runtime_error("Missing configuration key: " + std::string(key));
}
inline void version(const toml::table& t, int64_t expected) {
    if (exact<int64_t>(required(t, "version"), "version") != expected) throw std::runtime_error("Unsupported configuration version");
}
inline void unknown(std::string_view key) { throw std::runtime_error("Unknown configuration key: " + std::string(key)); }
}

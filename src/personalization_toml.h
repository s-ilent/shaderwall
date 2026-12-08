#pragma once
#include "personalization_model.h"
#include "parameter_toml.h"
#include "file_io.h"
#include <optional>
namespace swpersonal {
inline UserPreset read_preset(const toml::table& t) {
    for (const auto& [key, value] : t) {
        (void)value;
        if (key.str() != "id" && key.str() != "wallpaper" && key.str() != "label" && key.str() != "parameters") swconfig::unknown(key.str());
    }
    return {swconfig::exact<std::string>(swconfig::required(t, "id"), "id"), swconfig::exact<std::string>(swconfig::required(t, "wallpaper"), "wallpaper"),
        {swconfig::exact<std::string>(swconfig::required(t, "label"), "label"), swparam::read_overrides(swconfig::required(t, "parameters"))}};
}
template <class Record, class Read>
inline void read_records(const toml::node& node, std::vector<Record>& records, Read read) {
    const auto* array = node.as_array();
    if (!array || array->size() > maxRecords) throw std::runtime_error("Invalid personalization record array");
    records.reserve(array->size());
    for (const auto& item : *array) {
        const auto* t = item.as_table();
        if (!t) throw std::runtime_error("Personalization record must be a table");
        records.push_back(read(*t));
    }
}
inline Store parse(const std::string& bytes) {
    const auto t = swconfig::parse(bytes, maxBytes);
    swconfig::version(t, 1);
    Store s;
    for (const auto& [key, node] : t) {
        if (key.str() == "version") continue;
        if (key.str() == "presets")
            read_records(node, s.presets, read_preset);
        else
            swconfig::unknown(key.str());
    }
    validate(s);
    return s;
}
inline std::string serialize(const Store& s) {
    validate(s);
    toml::table t;
    t.insert("version", 1);
    toml::array presets;
    for (const auto& p : s.presets) {
        toml::table item;
        item.insert("id", p.id);
        item.insert("wallpaper", p.wallpaper);
        item.insert("label", p.preset.label);
        item.insert("parameters", swparam::write_overrides(p.preset.values));
        presets.push_back(std::move(item));
    }
    if (!presets.empty()) t.insert("presets", std::move(presets));
    return swconfig::serialize(t, maxBytes);
}
// A missing file is a new preset store; unreadable or malformed is an error.
// Capture bytes so the caller can guard against stale editors before saving.
inline std::optional<std::string> snapshot(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (status.type() == std::filesystem::file_type::not_found && (!ec || ec == std::errc::no_such_file_or_directory)) return std::nullopt;
    if (ec || !std::filesystem::is_regular_file(status)) throw std::runtime_error("Cannot inspect personalization store");
    return swfile::read(path, maxBytes, "personalization store");
}
inline Store load(const std::optional<std::string>& bytes) { return bytes ? parse(*bytes) : Store{}; }
// Caller serializes concurrent writers and supplies an atomic replacement.
// No file is changed until the complete candidate has been validated.
template <class AtomicWrite>
inline std::string save(const std::filesystem::path& path, const Store& store, const std::optional<std::string>& original, AtomicWrite write) {
    if (original) (void)parse(*original); // do not silently replace a rejected store
    auto bytes = serialize(store);
    if (snapshot(path) != original) throw std::runtime_error("Personalization store changed on disk. Reload before saving.");
    write(path, bytes);
    return bytes;
}
}

#pragma once
// The bundled shader catalogue shipped beside the executable. This is release
// data, not user configuration: profiles refer to an entry by "bundled:<id>"
// and the id is resolved here every time a shader is loaded, so a change to the
// bundled set reaches existing profiles without rewriting them.
//
// Portable: no Windows, renderer or ImGui dependency, so the schema and the
// resolution rules are exercised by the plain test executables.
#include "settings.h"
#include "../third_party/tomlplusplus/toml.hpp"
#include "config_toml.h"
#include "file_io.h" #include < algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace swdefaults {
inline constexpr size_t maxBytes = 64 * 1024, maxEntries = 64, maxTitle = 1024, maxId = 32, maxFile = 255;
// Canonical ids are lower-case ASCII so a hand-written profile never depends on
// case folding, while titles stay free-form UTF-8.
inline bool valid_id(std::string_view id) {
    if (id.empty() || id.size() > maxId) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
// A bundled payload is always a bare filename under <exe>/shaders. Separators,
// drive colons and dot entries are rejected so a shipped file cannot escape the
// install directory or address a sibling directory.
inline bool valid_file(std::string_view file) {
    if (file.empty() || file.size() > maxFile || file == "." || file == "..") return false;
    if (file.find_first_of("/\\:") != std::string_view::npos) return false;
    const auto dot = file.rfind('.');
    if (dot == std::string_view::npos || dot == 0) return false;
    std::string ext(file.substr(dot));
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return ext == ".hlsl" || ext == ".dxbc" || ext == ".swp" || ext == ".swg";
}
inline std::string trim_title(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
    return s.substr(start);
}
struct Entry {
    std::string id, file, title;
};
struct Config {
    std::string defaultSdr = "aurora", defaultHdr = "aurora";
    std::vector<Entry> entries;
    const Entry* find(std::string_view id) const {
        for (const auto& e : entries)
            if (e.id == id) return &e;
        return nullptr;
    }
    const std::string& default_id(bool hdr) const { return hdr ? defaultHdr : defaultSdr; }
    std::filesystem::path payload(const Entry& e, const std::filesystem::path& exe) const { return exe / "shaders" / std::filesystem::u8path(e.file); }
};
// Used when the shipped file is missing or unusable: the historical single
// default, so the desktop still draws without a catalogue.
inline Config legacy() {
    Config c;
    c.entries.push_back({"aurora", "aurora.hlsl", "Aurora"});
    return c;
}
inline Config parse(const std::string& text) {
    const auto t = swconfig::parse(text, maxBytes);
    swconfig::version(t, 1);
    Config c;
    c.entries.clear();
    bool haveSdr = false, haveHdr = false;
    for (const auto& [key, node] : t) {
        if (key.str() == "version") continue;
        if (key.str() == "default") {
            const auto* d = node.as_table();
            if (!d) throw std::runtime_error("defaults default must be a table");
            for (const auto& [k, value] : *d) {
                const auto raw = swconfig::exact<std::string>(value, k.str());
                if (!valid_id(raw)) throw std::runtime_error("Invalid bundled shader id: " + raw);
                if (k.str() == "sdr") {
                    c.defaultSdr = raw;
                    haveSdr = true;
                } else if (k.str() == "hdr") {
                    c.defaultHdr = raw;
                    haveHdr = true;
                } else
                    swconfig::unknown(k.str());
            }
        } else if (key.str() == "bundled") {
            const auto* list = node.as_array();
            if (!list || list->empty() || list->size() > maxEntries) throw std::runtime_error("bundled must be a non-empty array of at most 64 entries");
            for (const auto& item : *list) {
                const auto* table = item.as_table();
                if (!table) throw std::runtime_error("bundled entry must be a table");
                Entry e;
                for (const auto& [k, value] : *table) {
                    if (k.str() == "id")
                        e.id = swconfig::exact<std::string>(value, k.str());
                    else if (k.str() == "file")
                        e.file = swconfig::exact<std::string>(value, k.str());
                    else if (k.str() == "title")
                        e.title = swconfig::exact<std::string>(value, k.str());
                    else
                        swconfig::unknown(k.str());
                }
                if (!valid_id(e.id)) throw std::runtime_error("Invalid bundled shader id: " + e.id);
                if (!valid_file(e.file)) throw std::runtime_error("Invalid bundled shader file: " + e.file);
                if (e.title.empty() || e.title.size() > maxTitle || !swsettings::utf8(e.title)) throw std::runtime_error("Invalid bundled shader title for " + e.id);
                c.entries.push_back(std::move(e));
            }
        } else
            swconfig::unknown(key.str());
    }
    if (!haveSdr || !haveHdr) throw std::runtime_error("defaults default requires sdr and hdr");
    if (c.entries.empty()) throw std::runtime_error("defaults requires at least one bundled entry");
    // Ids name profiles; files and titles collapse into one library card each.
    // Compare trimmed titles so a padded duplicate cannot produce two cards.
    for (size_t i = 0; i < c.entries.size(); ++i)
        for (size_t j = i + 1; j < c.entries.size(); ++j) {
            const auto& a = c.entries[i];
            const auto& b = c.entries[j];
            if (a.id == b.id) throw std::runtime_error("Duplicate bundled shader id: " + a.id);
            if (a.file == b.file) throw std::runtime_error("Duplicate bundled shader file: " + a.file);
            if (trim_title(a.title) == trim_title(b.title)) throw std::runtime_error("Duplicate bundled shader title: " + a.title);
        }
    if (!c.find(c.defaultSdr)) throw std::runtime_error("defaults default sdr names no bundled entry: " + c.defaultSdr);
    if (!c.find(c.defaultHdr)) throw std::runtime_error("defaults default hdr names no bundled entry: " + c.defaultHdr);
    return c;
}
inline Config load(const std::filesystem::path& path) { return parse(swfile::read(path, maxBytes, "shader defaults file")); }
struct Loaded {
    Config config;
    std::string warning;
};
// A shipped-data mistake must not take the wallpaper down, and must not pass
// silently either: the caller logs the warning and keeps drawing the built-in
// default. An explicit bundled: reference is still a hard error at resolution.
inline Loaded load_optional(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(status)) return {legacy(), {}};
    try {
        return {load(path), {}};
    } catch (const std::exception& e) {
        return {legacy(), std::string("Ignoring shader defaults file: ") + e.what()};
    }
}
inline std::filesystem::path find(const Config& c, std::string_view id, const std::filesystem::path& exe) {
    const auto* e = c.find(id);
    return e ? c.payload(*e, exe) : std::filesystem::path{};
}
inline std::filesystem::path default_payload(const Config& c, const std::filesystem::path& exe, bool hdr) { return find(c, c.default_id(hdr), exe); }
// Shared by the profile and screensaver schemas.
inline constexpr std::string_view prefix = "bundled:";
inline bool is_ref(std::string_view value) { return value.rfind(prefix, 0) == 0; }
inline std::string_view ref_id(std::string_view value) { return value.substr(prefix.size()); }
}

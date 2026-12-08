#pragma once
#include "settings.h"
#include "playlist.h"
#include "playlist_migration.h"
#include "playlist_toml.h"
#include <map>
#include <vector>
#include <algorithm>
namespace swmulti {
inline constexpr size_t maxOutputs = 16;
// The desktop profile is not the single-settings file and cannot share its 64 KiB
// bound. A supported profile is 16 displays of up to 128 playlist entries, and an
// entry may carry a full set of assignment-local parameter values: the measured
// worst case is about 3.1 MB. A 64 KiB limit rejected configurations the schema
// itself declares legal, before any user input was involved. The bound is derived
// from that capacity with headroom, and it is still a hard limit: oversized data
// is refused rather than truncated.
inline constexpr size_t max_items_per_playlist = swplaylist::maxItems;
inline constexpr size_t maxParametersPerEntry = swparam::maxParams;
inline constexpr size_t maxDesktopProfileBytes = 8u * 1024u * 1024u;
static_assert(maxDesktopProfileBytes >= 16 * max_items_per_playlist * maxParametersPerEntry * 120,
    "desktop profile bound must admit the capacity the playlist schema declares");
struct Profile {
    std::string name;
    swsettings::Settings settings;
    // The playlist is the assignment. A single wallpaper is a one-entry playlist,
    // so there is no second editable shader/parameter fallback to keep in sync.
    // Version-2 profiles migrate here, and the renderer keeps consuming the
    // resolved appearance rather than this structure.
    swplaylist::Playlist playlist;
};
struct Config {
    bool all = true;
    swsettings::Settings defaults;
    // The assignment every automatic display inherits. Migrated from the
    // version-1/2 default shader and parameters into a one-entry playlist.
    swplaylist::Playlist defaultPlaylist;
    std::vector<Profile> outputs;
    double adapterBudget = 0;
};
inline std::string fold(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}
inline void validate(const Config& c) {
    if (!std::isfinite(c.adapterBudget) || c.adapterBudget < 0 || (c.adapterBudget > 0 && c.adapterBudget < 1) || c.adapterBudget > 1000) throw std::runtime_error("Adapter budget must be zero or 1..1000 ms/s");
    swsettings::validate(c.defaults);
    swplaylist::validate(c.defaultPlaylist);
    if (c.defaults.monitor != "primary") throw std::runtime_error("Defaults cannot pin a monitor");
    if (c.outputs.size() > maxOutputs || (!c.all && c.outputs.empty())) throw std::runtime_error("Profile requires 1..16 monitor sections in independent mode");
    std::set<std::string> names, ids;
    for (const auto& p : c.outputs) {
        swsettings::validate(p.settings);
        swplaylist::validate(p.playlist);
        if (p.name.empty() || !swsettings::utf8(p.name) || p.name.find_first_of("[]=") != std::string::npos || !names.insert(fold(p.name)).second || !ids.insert(fold(p.settings.monitor)).second) throw std::runtime_error("Invalid or duplicate monitor section/device");
        if (c.all && p.settings.monitor == "primary") throw std::runtime_error("All mode requires physical IDs for monitor overrides");
    }
}
// A legacy assignment becomes a one-entry playlist. The shader and parameter
// values are carried into the entry, so nothing about the old appearance is
// reinterpreted; the playlist is where they live now.
template <class KnownAsset>
inline swplaylist::Playlist migrate_playlist(const swsettings::Settings& s, const std::filesystem::path& profile, KnownAsset known_asset) {
    return swplaylist::migrate_legacy(s.shader, s.parameters, profile, known_asset);
}
inline swplaylist::Playlist migrate_playlist(const swsettings::Settings& s, const std::filesystem::path& profile = {}) {
    return swplaylist::migrate_legacy(s.shader, s.parameters, profile, [](const std::filesystem::path&) { return std::optional<std::string>{}; });
}
inline Config migrate(const swsettings::Settings& s, const std::filesystem::path& profile = {}) {
    Config c;
    c.all = false;
    c.defaults = s;
    c.defaults.monitor = "primary";
    c.defaultPlaylist = migrate_playlist(c.defaults, profile);
    c.outputs.push_back({"original", s, migrate_playlist(s, profile)});
    validate(c);
    c.defaults.shader.clear();
    c.defaults.parameters.clear();
    for (auto& output : c.outputs) {
        output.settings.shader.clear();
        output.settings.parameters.clear();
    }
    return c;
}
inline Config parse(std::string text, const std::filesystem::path& profile = {}) {
    const auto t = swconfig::parse(text, maxDesktopProfileBytes);
    const auto v = swconfig::exact<int64_t>(swconfig::required(t, "version"), "version");
    if (v == 1) return migrate(swsettings::parse(text), profile);
    if (v != 2 && v != 3) throw std::runtime_error("Unsupported profile version");
    Config c;
    const auto mode = swconfig::exact<std::string>(swconfig::required(t, "mode"), "mode");
    if (mode != "all" && mode != "independent") throw std::runtime_error("Unknown profile mode");
    c.all = mode == "all";
    // Each section keeps its own playlist text so a version-2 profile can be
    // migrated after its legacy shader and parameters have been inherited.
    std::optional<toml::table> defaultsPlaylist;
    std::vector<std::optional<toml::table>> outputPlaylists;
    for (const auto& [key, n] : t) {
        if (key.str() == "version" || key.str() == "mode") continue;
        if (key.str() == "adapter_budget")
            c.adapterBudget = swconfig::number(n, key.str());
        else if (key.str() == "defaults") {
            const auto* d = n.as_table();
            if (!d) throw std::runtime_error("defaults must be a table");
            for (const auto& [k, value] : *d) {
                if (k.str() == "playlist") {
                    const auto* p = value.as_table();
                    if (!p) throw std::runtime_error("defaults playlist must be a table");
                    defaultsPlaylist = *p;
                } else
                    swsettings::set_field(c.defaults, k.str(), value);
            }
        } else if (key.str() != "monitors")
            swconfig::unknown(key.str());
    }
    if (const auto* n = t.get("monitors")) {
        const auto* monitors = n->as_array();
        if (!monitors || monitors->size() > maxOutputs) throw std::runtime_error("monitors must be an array of at most 16 tables");
        for (const auto& item : *monitors) {
            const auto* table = item.as_table();
            if (!table) throw std::runtime_error("Monitor entry must be a table");
            Profile p{swconfig::exact<std::string>(swconfig::required(*table, "name"), "name"), c.defaults, {}};
            p.settings.monitor = swconfig::exact<std::string>(swconfig::required(*table, "device"), "device");
            std::optional<toml::table> playlist;
            for (const auto& [key, value] : *table) {
                if (key.str() == "playlist") {
                    const auto* p = value.as_table();
                    if (!p) throw std::runtime_error("monitor playlist must be a table");
                    playlist = *p;
                } else if (key.str() != "name" && key.str() != "device")
                    swsettings::set_field(p.settings, key.str(), value);
            }
            // Values inherit only for the same authored shader. An explicit
            // parameters table (including an empty one) replaces inheritance.
            if (p.settings.shader != c.defaults.shader && !table->contains("parameters")) p.settings.parameters.clear();
            outputPlaylists.push_back(std::move(playlist));
            c.outputs.push_back(std::move(p));
        }
    }
    // A version-3 profile must carry a playlist for every section. A version-2 one
    // carries none, so each assignment is migrated from its legacy shader and
    // parameters. Decoding inheritance happens above, before this point, so the
    // migrated entry sees the effective appearance rather than the raw section.
    if (v == 3) {
        if (!defaultsPlaylist) throw std::runtime_error("Version 3 profile requires a defaults playlist");
        c.defaultPlaylist = swplaylist::read_playlist(toml::table{*defaultsPlaylist});
        for (size_t i = 0; i < c.outputs.size(); ++i) {
            if (!outputPlaylists[i]) throw std::runtime_error("Version 3 profile requires a playlist for every monitor");
            c.outputs[i].playlist = swplaylist::read_playlist(toml::table{*outputPlaylists[i]});
        }
    } else {
        c.defaultPlaylist = migrate_playlist(c.defaults, profile);
        for (auto& out : c.outputs) out.playlist = migrate_playlist(out.settings, profile);
    }
    validate(c);
    c.defaults.shader.clear();
    c.defaults.parameters.clear();
    for (auto& output : c.outputs) {
        output.settings.shader.clear();
        output.settings.parameters.clear();
    }
    return c;
}
inline Config load(const std::filesystem::path& path) { return parse(swfile::read(path, maxDesktopProfileBytes, "profile"), path); }
inline toml::table desktop_fields(const swsettings::Settings& s) {
    auto fields = swsettings::write_fields(s);
    fields.erase("shader");
    fields.erase("parameters");
    return fields;
}
inline bool same_render_settings(swsettings::Settings a, swsettings::Settings b) {
    a.shader.clear();
    b.shader.clear();
    a.parameters.clear();
    b.parameters.clear();
    return swsettings::same(a, b);
}
inline std::string serialize(const Config& c) {
    validate(c);
    toml::table t;
    t.insert("version", 3);
    t.insert("mode", c.all ? "all" : "independent");
    if (c.adapterBudget > 0) t.insert("adapter_budget", c.adapterBudget);
    auto defaults = desktop_fields(c.defaults);
    defaults.insert("playlist", swplaylist::write_playlist(c.defaultPlaylist));
    t.insert("defaults", std::move(defaults));
    if (!c.outputs.empty()) {
        toml::array monitors;
        for (const auto& p : c.outputs) {
            auto item = desktop_fields(p.settings);
            item.insert("name", p.name);
            item.insert("device", p.settings.monitor);
            item.insert("playlist", swplaylist::write_playlist(p.playlist));
            monitors.push_back(std::move(item));
        }
        t.insert("monitors", std::move(monitors));
    }
    return swconfig::serialize(t, maxDesktopProfileBytes);
}
inline bool same(const Config& a, const Config& b) {
    if (a.all != b.all || a.adapterBudget != b.adapterBudget || !same_render_settings(a.defaults, b.defaults) || !swplaylist::same(a.defaultPlaylist, b.defaultPlaylist) || a.outputs.size() != b.outputs.size()) return false;
    for (size_t i = 0; i < a.outputs.size(); ++i)
        if (a.outputs[i].name != b.outputs[i].name || !same_render_settings(a.outputs[i].settings, b.outputs[i].settings) || !swplaylist::same(a.outputs[i].playlist, b.outputs[i].playlist)) return false;
    return true;
}
// Physical monitor IDs are case-insensitive. Missing/ambiguous IDs are not eligible.
inline int lookup(const std::vector<std::string>& ids, const std::string& id) {
    int result = -1;
    if (id.empty()) return -1;
    const auto key = fold(id);
    for (size_t i = 0; i < ids.size(); ++i)
        if (fold(ids[i]) == key) {
            if (result != -1) return -1;
            result = static_cast<int>(i);
        }
    return result;
}
inline std::wstring startup_command(const std::wstring& exe) {
    if (exe.empty() || exe.find(L'"') != std::wstring::npos) throw std::runtime_error("Invalid executable path");
    auto cmd = L"\"" + exe + L"\"";
    if (cmd.size() > 260) throw std::runtime_error("Autostart command exceeds Windows Run limit");
    return cmd;
}
}

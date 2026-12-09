#pragma once
#include "settings.h"
#include <map>
#include <vector>
#include <algorithm>
namespace swmulti {
inline constexpr size_t maxOutputs = 16;
struct Profile {
    std::string name;
    swsettings::Settings settings;
};
struct Config {
    bool all = true;
    swsettings::Settings defaults;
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
    if (c.defaults.monitor != "primary") throw std::runtime_error("Defaults cannot pin a monitor");
    if (c.outputs.size() > maxOutputs || (!c.all && c.outputs.empty())) throw std::runtime_error("Profile requires 1..16 monitor sections in independent mode");
    std::set<std::string> names, ids;
    for (const auto& p : c.outputs) {
        swsettings::validate(p.settings);
        if (p.name.empty() || !swsettings::utf8(p.name) || p.name.find_first_of("[]=") != std::string::npos || !names.insert(fold(p.name)).second || !ids.insert(fold(p.settings.monitor)).second) throw std::runtime_error("Invalid or duplicate monitor section/device");
        if (c.all && p.settings.monitor == "primary") throw std::runtime_error("All mode requires physical IDs for monitor overrides");
    }
}
inline Config migrate(const swsettings::Settings& s) {
    Config c;
    c.all = false;
    c.defaults = s;
    c.defaults.monitor = "primary";
    c.outputs.push_back({"original", s});
    validate(c);
    return c;
}
inline Config parse(std::string text) {
    const auto t = swconfig::parse(text, swsettings::max_bytes);
    const auto v = swconfig::exact<int64_t>(swconfig::required(t, "version"), "version");
    if (v == 1) return migrate(swsettings::parse(text));
    // A newer profile is read for the fields this build knows instead of being
    // rejected. An older build must still start after a newer one saved, and a
    // field it cannot interpret is ignored rather than fatal.
    const bool newer = v > 2;
    if (!newer) swconfig::version(t, 2);
    Config c;
    const auto mode = swconfig::exact<std::string>(swconfig::required(t, "mode"), "mode");
    if (mode != "all" && mode != "independent") throw std::runtime_error("Unknown profile mode");
    c.all = mode == "all";
    for (const auto& [key, n] : t) {
        if (key.str() == "version" || key.str() == "mode") continue;
        if (key.str() == "adapter_budget")
            c.adapterBudget = swconfig::number(n, key.str());
        else if (key.str() == "defaults") {
            const auto* d = n.as_table();
            if (!d) throw std::runtime_error("defaults must be a table");
            for (const auto& [k, value] : *d)
                if (!swsettings::set_field(c.defaults, k.str(), value) && !newer) swconfig::unknown(k.str());
        } else if (key.str() != "monitors") {
            if (!newer) swconfig::unknown(key.str());
        }
    }
    if (const auto* n = t.get("monitors")) {
        const auto* monitors = n->as_array();
        if (!monitors || monitors->size() > maxOutputs) throw std::runtime_error("monitors must be an array of at most 16 tables");
        for (const auto& item : *monitors) {
            const auto* table = item.as_table();
            if (!table) throw std::runtime_error("Monitor entry must be a table");
            Profile p{swconfig::exact<std::string>(swconfig::required(*table, "name"), "name"), c.defaults};
            p.settings.monitor = swconfig::exact<std::string>(swconfig::required(*table, "device"), "device");
            for (const auto& [key, value] : *table) {
                if (key.str() != "name" && key.str() != "device")
                    if (!swsettings::set_field(p.settings, key.str(), value) && !newer) swconfig::unknown(key.str());
            }
            // Values inherit only for the same authored shader. An explicit
            // parameters table (including an empty one) replaces inheritance.
            if (p.settings.shader != c.defaults.shader && !table->contains("parameters")) p.settings.parameters.clear();
            c.outputs.push_back(std::move(p));
        }
    }
    validate(c);
    return c;
}
inline Config load(const std::filesystem::path& path) { return parse(swfile::read(path, swsettings::max_bytes, "profile")); }
inline std::string serialize(const Config& c) {
    validate(c);
    toml::table t;
    t.insert("version", 2);
    t.insert("mode", c.all ? "all" : "independent");
    if (c.adapterBudget > 0) t.insert("adapter_budget", c.adapterBudget);
    t.insert("defaults", swsettings::write_fields(c.defaults));
    if (!c.outputs.empty()) {
        toml::array monitors;
        for (const auto& p : c.outputs) {
            auto item = swsettings::write_fields(p.settings);
            item.insert("name", p.name);
            item.insert("device", p.settings.monitor);
            monitors.push_back(std::move(item));
        }
        t.insert("monitors", std::move(monitors));
    }
    return swconfig::serialize(t, swsettings::max_bytes);
}
inline bool same(const Config& a, const Config& b) {
    if (a.all != b.all || a.adapterBudget != b.adapterBudget || !swsettings::same(a.defaults, b.defaults) || a.outputs.size() != b.outputs.size()) return false;
    for (size_t i = 0; i < a.outputs.size(); ++i)
        if (a.outputs[i].name != b.outputs[i].name || !swsettings::same(a.outputs[i].settings, b.outputs[i].settings)) return false;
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

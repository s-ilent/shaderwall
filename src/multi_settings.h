#pragma once
#include "settings.h"
#include <map>
#include <vector>
#include <algorithm>
namespace swmulti {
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
    if (c.outputs.size() > 16 || (!c.all && c.outputs.empty())) throw std::runtime_error("Profile requires 1..16 monitor sections in independent mode");
    std::set<std::string> names, ids;
    for (const auto& p : c.outputs) {
        swsettings::validate(p.settings);
        if (p.name.empty() || !swsettings::utf8(p.name) || p.name.find_first_of("[]=") != std::string::npos || !names.insert(fold(p.name)).second || !ids.insert(fold(p.settings.monitor)).second) throw std::runtime_error("Invalid or duplicate monitor section/device");
        if (c.all && p.settings.monitor == "primary") throw std::runtime_error("All mode requires physical IDs for monitor overrides");
    }
}
using Fields = std::map<std::string, std::string>;
inline swsettings::Settings fields(const Fields& f, swsettings::Settings base) {
    for (const auto& kv : f) {
        if (kv.first == "device")
            base.monitor = kv.second;
        else
            swsettings::set_field(base, kv.first, kv.second);
    }
    swsettings::validate(base);
    return base;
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
    if (text.size() > swsettings::max_bytes) throw std::runtime_error("Profile exceeds 64 KiB");
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
    std::istringstream in(text);
    std::string l;
    Fields root, defaults;
    std::vector<std::pair<std::string, Fields>> sections;
    Fields* current = &root;
    bool haveDefaults = false;
    while (std::getline(in, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!swsettings::utf8(l)) throw std::runtime_error("Invalid UTF-8 in profile");
        if (l.empty() || l[0] == '#') continue;
        if (l == "[defaults]") {
            if (haveDefaults) throw std::runtime_error("Duplicate defaults section");
            haveDefaults = true;
            current = &defaults;
            continue;
        }
        if (l.rfind("[monitor:", 0) == 0 && l.back() == ']') {
            if (sections.size() >= 16) throw std::runtime_error("Too many monitor sections");
            sections.push_back({l.substr(9, l.size() - 10), {}});
            current = &sections.back().second;
            continue;
        }
        auto eq = l.find('=');
        if (eq == std::string::npos || !current->emplace(l.substr(0, eq), l.substr(eq + 1)).second) throw std::runtime_error("Invalid or duplicate profile field");
    }
    if (root.count("version") && root.at("version") == "1") return migrate(swsettings::parse(text));
    if ((root.size() != 2 && !(root.size() == 3 && root.count("adapter_budget"))) || !root.count("version") || root.at("version") != "2" || !root.count("mode")) throw std::runtime_error("Expected version=2 and mode=all|independent");
    Config c;
    if (root.count("adapter_budget")) c.adapterBudget = swsettings::number(root.at("adapter_budget"));
    auto mode = root.at("mode");
    if (mode != "all" && mode != "independent") throw std::runtime_error("Unknown profile mode");
    c.all = mode == "all";
    if (defaults.count("device")) throw std::runtime_error("Device belongs in monitor section");
    c.defaults = fields(defaults, {});
    for (auto& section : sections) {
        if (!section.second.count("device")) throw std::runtime_error("Monitor section requires device");
        c.outputs.push_back({section.first, fields(section.second, c.defaults)});
    }
    validate(c);
    return c;
}
inline Config load(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open profile");
    std::string text(swsettings::max_bytes + 1, '\0');
    f.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (f.bad()) throw std::runtime_error("Cannot read profile");
    text.resize(static_cast<size_t>(f.gcount()));
    return parse(text);
}
inline std::string serialize(const Config& c) {
    validate(c);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::boolalpha << std::setprecision(std::numeric_limits<double>::max_digits10) << "version=2\nmode=" << (c.all ? "all" : "independent") << '\n';
    if (c.adapterBudget > 0) out << "adapter_budget=" << c.adapterBudget << '\n';
    out << "[defaults]\n";
    swsettings::write_fields(out, c.defaults);
    for (const auto& p : c.outputs) {
        out << "\n[monitor:" << p.name << "]\ndevice=" << p.settings.monitor << '\n';
        swsettings::write_fields(out, p.settings);
    }
    auto text = out.str();
    if (text.size() > swsettings::max_bytes) throw std::runtime_error("Profile exceeds 64 KiB");
    return text;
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
    for (size_t i = 0; i < ids.size(); ++i)
        if (fold(ids[i]) == fold(id)) {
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

#pragma once
// The settings editor uses exactly the renderer's profile schema. No ImGui or
// Win32 dependencies here; these operations are exercised by portable tests.
#include "multi_settings.h"
#include <optional>
namespace sweditor {
namespace fs = std::filesystem;
using swmulti::Config;
using swsettings::Settings;
inline std::optional<std::string> snapshot(const fs::path& p) {
    std::error_code ec;
    auto st = fs::symlink_status(p, ec);
    if (st.type() == fs::file_type::not_found || ec == std::errc::no_such_file_or_directory) return std::nullopt;
    if (ec || !fs::is_regular_file(p)) throw std::runtime_error("Cannot inspect profile file");
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open profile file");
    std::string s(swsettings::max_bytes + 1, '\0');
    f.read(s.data(), static_cast<std::streamsize>(s.size()));
    if (f.bad()) throw std::runtime_error("Cannot read profile file");
    s.resize(static_cast<size_t>(f.gcount()));
    if (s.size() > swsettings::max_bytes) throw std::runtime_error("Profile exceeds 64 KiB");
    return s;
}
inline void assert_unchanged(const fs::path& p, const std::optional<std::string>& original) {
    if (snapshot(p) != original) throw std::runtime_error("Profile changed on disk. Reload it before saving.");
}
inline int find(const Config& c, const std::string& id) {
    for (size_t i = 0; i < c.outputs.size(); ++i)
        if (swmulti::fold(c.outputs[i].settings.monitor) == swmulti::fold(id)) return static_cast<int>(i);
    return -1;
}
inline size_t add(Config& c, const std::string& id) {
    if (id.empty() || id == "primary" || find(c, id) >= 0) throw std::runtime_error("Choose an unambiguous, unconfigured physical monitor");
    auto next = c;
    auto s = next.defaults;
    s.monitor = id;
    std::string name;
    for (unsigned i = 1;; ++i) {
        name = "display-" + std::to_string(i);
        if (std::none_of(next.outputs.begin(), next.outputs.end(), [&](const auto& p) { return swmulti::fold(p.name) == name; })) break;
    }
    next.outputs.push_back({name, s});
    swmulti::validate(next);
    c = std::move(next);
    return c.outputs.size() - 1;
}
inline void remove(Config& c, size_t i) {
    auto next = c;
    if (i >= next.outputs.size()) throw std::runtime_error("No selected monitor profile");
    next.outputs.erase(next.outputs.begin() + static_cast<std::ptrdiff_t>(i));
    swmulti::validate(next);
    c = std::move(next);
}
inline void reset_override(Config& c, size_t i) {
    auto& s = c.outputs.at(i).settings;
    auto id = s.monitor;
    s = c.defaults;
    s.monitor = std::move(id);
}
inline bool supported(const fs::path& p) {
    auto e = swmulti::fold(p.extension().u8string());
    return e == ".hlsl" || e == ".glsl" || e == ".json" || e == ".dxbc" || e == ".swp";
}
inline void validate_paths(const Config& c, const fs::path& profile, const fs::path& exe) {
    swmulti::validate(c);
    auto check = [&](const Settings& s) {auto p=swsettings::resolve_shader(s,profile,exe);if(!supported(p)||!fs::is_regular_file(p))throw std::runtime_error("Missing or unsupported shader: "+p.u8string()); };
    if (c.all) check(c.defaults);
    for (const auto& p : c.outputs) check(p.settings);
}
// Shader, render scale, HDR and per-output budgets are live; topology and global workload policy remain structural.
inline bool live_fields(const Settings& a, const Settings& b) { return a.monitor == b.monitor && a.pauseGpu == b.pauseGpu && a.pauseFullscreen == b.pauseFullscreen && a.pauseApps == b.pauseApps; }
inline bool live_compatible(const Config& a, const Config& b) {
    if (a.adapterBudget != b.adapterBudget || a.all != b.all || a.outputs.size() != b.outputs.size() || !live_fields(a.defaults, b.defaults)) return false;
    for (size_t i = 0; i < a.outputs.size(); ++i) {
        const auto& x = a.outputs[i];
        const auto& y = b.outputs[i];
        if (x.name != y.name || !live_fields(x.settings, y.settings)) return false;
    }
    return true;
}
}

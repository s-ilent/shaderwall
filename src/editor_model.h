#pragma once
// The settings editor uses exactly the renderer's profile schema. No ImGui or
// Win32 dependencies here; these operations are exercised by portable tests.
#include "multi_settings.h"
#include "parameter_file.h"
#include "defaults_config.h"
#include "playlist_asset.h"
#include "utf8_path.h"
#include <optional>
namespace sweditor {
namespace fs = std::filesystem;
using swmulti::Config;
using swsettings::Settings;
inline std::optional<std::string> snapshot(const fs::path& p, size_t limit = swsettings::max_bytes) {
    std::error_code ec;
    auto st = fs::symlink_status(p, ec);
    if (st.type() == fs::file_type::not_found || ec == std::errc::no_such_file_or_directory) return std::nullopt;
    if (ec || !fs::is_regular_file(p)) throw std::runtime_error("Cannot inspect profile file");
    return swfile::read(p, limit, "profile file");
}
inline void assert_unchanged(const fs::path& p, const std::optional<std::string>& original, size_t limit = swsettings::max_bytes) {
    if (snapshot(p, limit) != original) throw std::runtime_error("Profile changed on disk. Reload it before saving.");
}
inline int find(const Config& c, const std::string& id) {
    const auto key = swmulti::fold(id);
    for (size_t i = 0; i < c.outputs.size(); ++i)
        if (swmulti::fold(c.outputs[i].settings.monitor) == key) return static_cast<int>(i);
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
    next.outputs.push_back({name, s, next.defaultPlaylist});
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
    c.outputs.at(i).playlist = c.defaultPlaylist;
}
inline bool supported(const fs::path& p) { return swformat::has(swmulti::fold(swutf8::path(p.extension())), swformat::Import); }
inline void validate_paths(const Config& c, const fs::path&, const fs::path& exe, const swdefaults::Config& catalog,
    const Config* committed = nullptr, const fs::path& libraryRoot = {}) {
    swmulti::validate(c);
    auto check = [&](const swplaylist::Playlist& playlist, const swplaylist::Playlist* prior, bool hdr) {
        for (const auto& item : playlist.items) {
            const auto old = prior ? swplaylist::find(*prior, item.id) : std::nullopt;
            if (old && swplaylist::same_appearance(prior->items[*old], item)) continue;
            const auto asset = swselection::resolve_asset(item.selection.wallpaper, libraryRoot, catalog, exe, hdr);
            if (!asset || !supported(asset->payload)) throw std::runtime_error("Missing or unsupported wallpaper: " + item.selection.wallpaper);
            // A schema change on a committed reference is diagnosed during activation.
            // A newly authored entry must have well-typed local values.
            swparam::validate_file_overrides(asset->payload, item.parameters);
        }
    };
    if (c.all) check(c.defaultPlaylist, committed ? &committed->defaultPlaylist : nullptr, c.defaults.hdr);
    for (const auto& p : c.outputs) {
        const auto index = committed ? find(*committed, p.settings.monitor) : -1;
        const auto* prior = index >= 0 ? &committed->outputs[static_cast<size_t>(index)].playlist : committed && committed->all ? &committed->defaultPlaylist
                                                                                                                                : nullptr;
        check(p.playlist, prior, p.settings.hdr);
    }
}
// Shader, render scale, HDR and per-output budgets are live; topology and global workload policy remain structural.
inline bool live_fields(const Settings& a, const Settings& b) { return a.monitor == b.monitor && a.backend == b.backend && a.pauseGpu == b.pauseGpu && a.pauseFullscreen == b.pauseFullscreen && a.pauseApps == b.pauseApps; }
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

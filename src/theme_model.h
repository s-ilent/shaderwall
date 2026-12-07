#pragma once
// Editor-only versioned appearance preferences. No ImGui or Windows dependency.
// The palettes and colour maths are portable and live in ui/theme_palette.h;
// only the persisted preference document belongs to this product.
#include "ui/theme_palette.h"
#include "settings.h"
#include <string>
namespace swtheme {
struct Preferences {
    std::string theme = "catppuccin";
    bool compact = false, customAccent = false;
    RGB accent = 0x76aaa5;
    double scale = 1.;
};
inline bool same(const Preferences& a, const Preferences& b) { return a.theme == b.theme && a.compact == b.compact && a.customAccent == b.customAccent && a.accent == b.accent && a.scale == b.scale; }
inline const Preset& preset(const std::string& id) {
    for (const auto& p : presets)
        if (id == p.id) return p;
    throw std::runtime_error("Unknown appearance theme: " + id);
}
inline void validate(const Preferences& p) {
    if (p.theme != "system") (void)preset(p.theme);
    if (p.accent > 0xffffff || !std::isfinite(p.scale) || p.scale < .85 || p.scale > 1.5) throw std::runtime_error("Invalid appearance scale or accent");
}
inline Palette palette(const Preferences& p, bool systemLight) {
    validate(p);
    auto c = preset(p.theme == "system" ? (systemLight ? "light" : "graphite") : p.theme).palette;
    if (p.customAccent) c.accent = p.accent;
    // Keep an accent visible on both the panel and control surface, even with a user-selected near-background colour.
    const RGB toward = luminance(c.background) > .5 ? 0u : 0xffffffu;
    for (int i = 0; i < 32 && (contrast(c.accent, c.surface) < 3 || contrast(c.accent, c.control) < 3); ++i) c.accent = blend(c.accent, toward, .12);
    return c;
}
inline std::string hex(RGB c) {
    std::ostringstream out;
    out << std::hex << std::setw(6) << std::setfill('0') << c;
    return out.str();
}
inline RGB unhex(const std::string& s) {
    if (s.size() != 6) throw std::runtime_error("Accent must be six hex digits");
    RGB n = 0;
    for (char c : s) {
        unsigned v = c >= '0' && c <= '9' ? unsigned(c - '0') : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10)
            : c >= 'A' && c <= 'F'                                                   ? unsigned(c - 'A' + 10)
                                                                                     : 16u;
        if (v >= 16) throw std::runtime_error("Accent must be six hex digits");
        n = n * 16 + v;
    }
    return n;
}
inline std::string serialize(const Preferences& p) {
    validate(p);
    toml::table t{{"version", 1}, {"theme", p.theme}, {"density", p.compact ? "compact" : "comfortable"},
        {"scale", p.scale}, {"custom_accent", p.customAccent}, {"accent", hex(p.accent)}};
    return swconfig::serialize(t, 4096);
}
inline Preferences parse(std::string bytes) {
    const auto t = swconfig::parse(bytes, 4096);
    swconfig::version(t, 1);
    Preferences p;
    for (const auto& [key, n] : t) {
        const auto k = key.str();
        if (k == "version") continue;
        if (k == "theme")
            p.theme = swconfig::exact<std::string>(n, k);
        else if (k == "density") {
            const auto v = swconfig::exact<std::string>(n, k);
            if (v != "compact" && v != "comfortable") throw std::runtime_error("Unknown appearance density");
            p.compact = v == "compact";
        } else if (k == "scale")
            p.scale = swconfig::number(n, k);
        else if (k == "custom_accent")
            p.customAccent = swconfig::exact<bool>(n, k);
        else if (k == "accent")
            p.accent = unhex(swconfig::exact<std::string>(n, k));
        else
            swconfig::unknown(k);
    }
    validate(p);
    return p;
}
inline Preferences load(const std::filesystem::path& path) { return parse(swfile::read(path, 4096, "appearance file")); }
}

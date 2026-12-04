#pragma once
// Editor-only semantic palettes and versioned appearance preferences. No ImGui or Windows dependency.
#include "settings.h"
#include <array>
#include <algorithm>
#include <cstdint>
namespace swtheme {
using RGB = std::uint32_t;
struct Palette {
    RGB background, surface, control, border, accent, text, muted, success, warning, error;
};
struct Preset {
    const char* id;
    const char* name;
    Palette palette;
};
inline constexpr std::array<Preset, 5> presets{{{"graphite", "Graphite", {0x181818, 0x222222, 0x303030, 0x414141, 0x76aaa5, 0xe8e8e8, 0xaaaaaa, 0x85c9a3, 0xf1bd75, 0xff9892}},
    {"spectrum", "Spectrum-inspired", {0x252525, 0x303030, 0x393939, 0x505050, 0x6aafff, 0xf0f0f0, 0xbcbcbc, 0x85c9a3, 0xf1bd75, 0xff9892}},
    {"tokyo-night", "Tokyo Night-inspired", {0x1a1b26, 0x24283b, 0x343b58, 0x414868, 0x7aa2f7, 0xc0caf5, 0xa9b5dd, 0x9ece6a, 0xe0af68, 0xf7768e}},
    {"catppuccin", "Catppuccin-inspired", {0x1e1e2e, 0x181825, 0x313244, 0x45475a, 0xcba6f7, 0xcdd6f4, 0xa6adc8, 0xa6e3a1, 0xf9e2af, 0xf38ba8}},
    {"light", "Fluent-inspired light", {0xf3f3f3, 0xffffff, 0xe9e9e9, 0xbcbcbc, 0x0067c0, 0x202020, 0x565656, 0x18653d, 0x805100, 0xa5252a}}}};
struct Preferences {
    std::string theme = "graphite";
    bool compact = false, customAccent = false;
    RGB accent = 0x76aaa5;
    double scale = 1.;
};
inline const Preset& preset(const std::string& id) {
    for (const auto& p : presets)
        if (id == p.id) return p;
    throw std::runtime_error("Unknown appearance theme: " + id);
}
inline void validate(const Preferences& p) {
    if (p.theme != "system") (void)preset(p.theme);
    if (p.accent > 0xffffff || !std::isfinite(p.scale) || p.scale < .85 || p.scale > 1.5) throw std::runtime_error("Invalid appearance scale or accent");
}
inline unsigned component(RGB c, unsigned shift) { return (c >> shift) & 255u; }
inline double linear(unsigned c) {
    double v = double(c) / 255.;
    return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
}
inline double luminance(RGB c) { return .2126 * linear(component(c, 16)) + .7152 * linear(component(c, 8)) + .0722 * linear(component(c, 0)); }
inline double contrast(RGB a, RGB b) {
    auto x = luminance(a), y = luminance(b);
    return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
inline RGB blend(RGB a, RGB b, double t) {
    RGB c = 0;
    for (unsigned shift : {0u, 8u, 16u}) {
        auto n = static_cast<unsigned>(std::lround(component(a, shift) * (1 - t) + component(b, shift) * t));
        c |= n << shift;
    }
    return c;
}
inline RGB readable_tint(RGB base, RGB accent, RGB text, double amount) {
    for (int i = 0; i < 16; ++i) {
        auto c = blend(base, accent, amount);
        if (contrast(c, text) >= 4.5) return c;
        amount *= .5;
    }
    return base;
}
inline RGB ink(RGB bg) { return contrast(bg, 0xffffff) > contrast(bg, 0) ? 0xffffff : 0; }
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
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "version=1\ntheme=" << p.theme << "\ndensity=" << (p.compact ? "compact" : "comfortable") << "\nscale=" << std::setprecision(17) << p.scale << "\ncustom_accent=" << std::boolalpha << p.customAccent << "\naccent=" << hex(p.accent) << '\n';
    return out.str();
}
inline Preferences parse(std::string bytes) {
    if (bytes.size() > 4096) throw std::runtime_error("Appearance file exceeds 4 KiB");
    if (bytes.compare(0, 3, "\xef\xbb\xbf") == 0) bytes.erase(0, 3);
    Preferences p;
    std::set<std::string> seen;
    std::istringstream in(bytes);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!swsettings::utf8(line)) throw std::runtime_error("Invalid appearance text");
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error("Expected appearance key=value");
        auto k = line.substr(0, eq), v = line.substr(eq + 1);
        if (!seen.insert(k).second) throw std::runtime_error("Duplicate appearance key: " + k);
        if (k == "version") {
            if (v != "1") throw std::runtime_error("Unsupported appearance version");
        } else if (k == "theme")
            p.theme = v;
        else if (k == "density") {
            if (v != "compact" && v != "comfortable") throw std::runtime_error("Unknown appearance density");
            p.compact = v == "compact";
        } else if (k == "scale")
            p.scale = swsettings::number(v);
        else if (k == "custom_accent")
            p.customAccent = swsettings::boolean(v);
        else if (k == "accent")
            p.accent = unhex(v);
        else
            throw std::runtime_error("Unknown appearance key: " + k);
    }
    if (!seen.count("version")) throw std::runtime_error("Appearance version required");
    validate(p);
    return p;
}
inline Preferences load(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open appearance file");
    std::string bytes(4097, '\0');
    f.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (f.bad()) throw std::runtime_error("Cannot read appearance file");
    bytes.resize(static_cast<size_t>(f.gcount()));
    return parse(bytes);
}
}

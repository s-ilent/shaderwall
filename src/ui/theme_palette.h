#pragma once
// Portable semantic palettes and colour maths. No ImGui, Windows, TOML or
// ShaderWall dependency: any project can adopt this header on its own.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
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
inline constexpr std::array<Preset, 5> presets{{{"graphite", "Graphite", {0x232426, 0x2c2e30, 0x393b3e, 0x4a4d50, 0x76aaa5, 0xe8e8e8, 0xaaaaaa, 0x85c9a3, 0xf1bd75, 0xff9892}},
    {"spectrum", "Spectrum-inspired", {0x252525, 0x303030, 0x393939, 0x505050, 0x6aafff, 0xf0f0f0, 0xbcbcbc, 0x85c9a3, 0xf1bd75, 0xff9892}},
    {"tokyo-night", "Tokyo Night-inspired", {0x1a1b26, 0x24283b, 0x343b58, 0x414868, 0x7aa2f7, 0xc0caf5, 0xa9b5dd, 0x9ece6a, 0xe0af68, 0xf7768e}},
    {"catppuccin", "Catppuccin-inspired", {0x1e1e2e, 0x181825, 0x313244, 0x45475a, 0xcba6f7, 0xcdd6f4, 0xa6adc8, 0xa6e3a1, 0xf9e2af, 0xf38ba8}},
    {"light", "Fluent-inspired light", {0xf3f3f3, 0xffffff, 0xe9e9e9, 0xbcbcbc, 0x0067c0, 0x202020, 0x565656, 0x18653d, 0x805100, 0xa5252a}}}};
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
}

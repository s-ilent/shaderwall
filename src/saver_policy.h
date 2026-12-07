#pragma once
#include "settings.h"
#include "shader_formats.h"
#include "utf8_path.h"
#include <cstdint>
#include <cwctype>
#include <vector>
#include <cstdlib>
namespace swsaver {
enum class Mode { Config,
    Full,
    Preview };
struct Invocation {
    Mode mode = Mode::Config;
    uintptr_t parent = 0;
};
inline uintptr_t handle(const std::wstring& s) {
    size_t i = 0;
    unsigned base = 10;
    if (s.size() > 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X')) {
        i = 2;
        base = 16;
    }
    if (i == s.size()) throw std::runtime_error("Missing window handle");
    uintptr_t v = 0;
    for (; i < s.size(); ++i) {
        wchar_t c = s[i];
        unsigned d = c >= L'0' && c <= L'9' ? unsigned(c - L'0') : c >= L'a' && c <= L'f' ? unsigned(c - L'a' + 10)
            : c >= L'A' && c <= L'F'                                                      ? unsigned(c - L'A' + 10)
                                                                                          : 16u;
        if (d >= base || v > (std::numeric_limits<uintptr_t>::max() - d) / base) throw std::runtime_error("Invalid window handle");
        v = v * base + d;
    }
    if (!v) throw std::runtime_error("Null window handle");
    return v;
}
inline Invocation parse_args(std::vector<std::wstring> a) {
    if (a.empty()) return {};
    auto s = a[0];
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    if (s.size() < 2 || (s[0] != L'/' && s[0] != L'-')) throw std::runtime_error("Expected /s, /c or /p HWND");
    if (s[1] == L's' && s.size() == 2 && a.size() == 1) return {Mode::Full, 0};
    if (s[1] != L'c' && s[1] != L'p') throw std::runtime_error("Unknown screensaver switch");
    auto mode = s[1] == L'c' ? Mode::Config : Mode::Preview;
    if (s.size() == 2) {
        if (a.size() == 2) return {mode, handle(a[1])};
        if (a.size() == 1 && mode == Mode::Config) return {mode, 0};
    } else if (s[2] == L':' && a.size() == 1)
        return {mode, handle(s.substr(3))};
    throw std::runtime_error("Invalid screensaver arguments");
}
struct Config {
    std::string shader;
    double fps = 20, scale = .5;
    bool allowHDR = true, packedHDR = true;
    swparam::Overrides parameters{};
};
inline bool same(const Config& a, const Config& b) {
    return std::tie(a.shader, a.fps, a.scale, a.allowHDR, a.packedHDR) == std::tie(b.shader, b.fps, b.scale, b.allowHDR, b.packedHDR) && swparam::same_overrides(a.parameters, b.parameters);
}
inline void validate(const Config& c) {
    swparam::validate_overrides(c.parameters);
    if (c.shader.empty() && !c.parameters.empty()) throw std::runtime_error("Built-in saver has no parameters");
    if (!swrefresh::valid_fps(c.fps) || !std::isfinite(c.scale) || c.scale < .1 || c.scale > 1) throw std::runtime_error("FPS must be 1..1000 and scale 0.1..1");
    if (!swsettings::utf8(c.shader)) throw std::runtime_error("Invalid shader path");
    if (c.shader.empty()) return;
    // A bundled reference is an id into the shipped catalogue, so it stays
    // stable across installs and follows a bundled update like a profile does.
    if (swsettings::is_bundled(c.shader)) {
        if (!swsettings::bundled_id_valid(swsettings::bundled_id(c.shader))) throw std::runtime_error("Invalid bundled shader id");
        return;
    }
    auto path = std::filesystem::path(swutf8::widen(c.shader));
    auto ext = path.extension().string();
    for (auto& ch : ext)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
    if (!swformat::has(ext, swformat::ScreenSaver)) throw std::runtime_error("Screensaver requires HLSL, DXBC, SWP or a graph source (precompile GLSL first)");
    if (!path.is_absolute()) throw std::runtime_error("Screensaver shader path must be absolute");
}
inline Config parse(std::string text) {
    const auto t = swconfig::parse(text, swsettings::max_bytes);
    swconfig::version(t, 2);
    Config c;
    for (const auto& [key, n] : t) {
        if (key.str() == "version") continue;
        if (key.str() == "shader")
            c.shader = swconfig::exact<std::string>(n, key.str());
        else if (key.str() == "parameters")
            c.parameters = swparam::read_overrides(n);
        else if (key.str() == "fps")
            c.fps = swconfig::number(n, key.str());
        else if (key.str() == "scale")
            c.scale = swconfig::number(n, key.str());
        else if (key.str() == "hdr")
            c.allowHDR = swconfig::exact<bool>(n, key.str());
        else if (key.str() == "packed_hdr")
            c.packedHDR = swconfig::exact<bool>(n, key.str());
        else
            swconfig::unknown(key.str());
    }
    validate(c);
    return c;
}
inline std::string serialize(const Config& c) {
    validate(c);
    toml::table t{{"version", 2}, {"shader", c.shader}, {"fps", c.fps}, {"scale", c.scale}, {"hdr", c.allowHDR}, {"packed_hdr", c.packedHDR}};
    t.insert("parameters", swparam::write_overrides(c.parameters));
    return swconfig::serialize(t, swsettings::max_bytes);
}
inline bool moved(int32_t x, int32_t y, int32_t a, int32_t b) { return std::abs(int64_t(x) - a) >= 4 || std::abs(int64_t(y) - b) >= 4; }
inline constexpr char default_shader[] = R"(
void mainImage(out float4 c,float2 p){
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*.12;
    float2 center=float2(.43*sin(t*.71),.31*cos(t*.83));
    float2 q=uv-center;
    float a=exp(-dot(q,q)*9.0)*(.65+.35*sin(q.x*12+q.y*8+t*2));
    c=float4(a*float3(.035,.11,.16),1);
})";
}

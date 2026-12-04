#pragma once
#include "settings.h"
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
    std::string sdr, hdr;
    double fps = 20, scale = .5;
    bool advanced = false;
};
inline void validate(const Config& c) {
    if (!std::isfinite(c.fps) || c.fps < 1 || c.fps > 60 || !std::isfinite(c.scale) || c.scale < .1 || c.scale > 1) throw std::runtime_error("FPS must be 1..60 and scale 0.1..1");
    for (const auto* p : {&c.sdr, &c.hdr}) {
        if (!swsettings::utf8(*p)) throw std::runtime_error("Invalid shader path");
        if (p->empty()) continue;
        auto path = std::filesystem::u8path(*p);
        auto ext = path.extension().string();
        for (auto& ch : ext)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        if (ext != ".hlsl" && ext != ".dxbc" && ext != ".swp") throw std::runtime_error("Screensaver requires HLSL, DXBC or SWP (precompile GLSL first)");
        if (!path.is_absolute()) throw std::runtime_error("Screensaver shader path must be absolute");
    }
}
inline Config parse(std::string text) {
    if (text.size() > swsettings::max_bytes) throw std::runtime_error("Screensaver settings too large");
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
    Config c;
    std::istringstream in(text);
    std::string line;
    std::set<std::string> seen;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!swsettings::utf8(line)) throw std::runtime_error("Invalid settings text");
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error("Expected key=value");
        auto k = line.substr(0, eq), v = line.substr(eq + 1);
        if (!seen.insert(k).second) throw std::runtime_error("Duplicate screensaver setting");
        if (k == "version") {
            if (v != "1") throw std::runtime_error("Unsupported screensaver settings version");
        } else if (k == "sdr_shader")
            c.sdr = v;
        else if (k == "hdr_shader")
            c.hdr = v;
        else if (k == "fps")
            c.fps = swsettings::number(v);
        else if (k == "scale")
            c.scale = swsettings::number(v);
        else if (k == "hdr")
            c.advanced = swsettings::boolean(v);
        else
            throw std::runtime_error("Unknown screensaver setting: " + k);
    }
    if (!seen.count("version")) throw std::runtime_error("Missing screensaver settings version");
    validate(c);
    return c;
}
inline std::string serialize(const Config& c) {
    validate(c);
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha << "version=1\nsdr_shader=" << c.sdr << "\nhdr_shader=" << c.hdr << "\nfps=" << c.fps << "\nscale=" << c.scale << "\nhdr=" << c.advanced << '\n';
    auto s = o.str();
    if (s.size() > swsettings::max_bytes) throw std::runtime_error("Screensaver settings too large");
    return s;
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

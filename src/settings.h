#pragma once
// Portable, strict, versioned UTF-8 key=value settings. No external parser dependency.
#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
#include <set>
#include <stdexcept>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <tuple>
#include "performance_policy.h"
#include "file_io.h"
namespace swsettings {
inline constexpr size_t max_bytes = 64 * 1024;
struct Settings {
    std::string shader, monitor = "primary"; // monitor is primary or an OS monitor interface path.
    double fps = 20, scale = .5;
    bool hdr = true, pause = true, recovery = true; // Allow HDR when the OS enables it.
    bool highPrecisionSDR = false, packedHDR = false;
    bool adaptiveResolution = false;
    bool pauseFullscreen = false, pauseGpu = true;
    std::string pauseApps;
    double gpuBudget = 0;
};
inline bool utf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        unsigned a = static_cast<unsigned char>(s[i++]);
        if (a < 0x80) {
            if (a < 32 || a == 127) return false;
            continue;
        }
        unsigned count = 0, cp = 0, min = 0;
        if (a >= 0xc2 && a <= 0xdf) {
            count = 1;
            cp = a & 31;
            min = 0x80;
        } else if (a >= 0xe0 && a <= 0xef) {
            count = 2;
            cp = a & 15;
            min = 0x800;
        } else if (a >= 0xf0 && a <= 0xf4) {
            count = 3;
            cp = a & 7;
            min = 0x10000;
        } else
            return false;
        if (count > s.size() - i) return false;
        while (count--) {
            unsigned b = static_cast<unsigned char>(s[i++]);
            if ((b & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (b & 63);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
inline void validate(const Settings& s) {
    if (!std::isfinite(s.fps) || s.fps < 1 || s.fps > 60 || !std::isfinite(s.scale) || s.scale < .1 || s.scale > 1) throw std::runtime_error("Settings FPS must be 1..60 and scale 0.1..1");
    if (!std::isfinite(s.gpuBudget) || s.gpuBudget < 0 || s.gpuBudget > 1000) throw std::runtime_error("GPU budget must be 0..1000 ms/s");
    if (!utf8(s.pauseApps)) throw std::runtime_error("Invalid UTF-8 in pause applications");
    (void)swperf::names(s.pauseApps);
    if (!utf8(s.shader) || !utf8(s.monitor) || s.monitor.empty()) throw std::runtime_error("Invalid UTF-8 or control character in settings path/monitor");
    if (s.monitor != "primary" && s.monitor.rfind("\\\\?\\", 0) != 0) throw std::runtime_error("Settings monitor must be primary or a monitor interface path (use --monitor N --save-settings)");
}
inline double number(const std::string& v) {
    std::istringstream in(v);
    in.imbue(std::locale::classic());
    double n = 0;
    in >> std::noskipws >> n;
    if (!in || in.peek() != std::char_traits<char>::eof() || !std::isfinite(n)) throw std::runtime_error("Invalid settings number: " + v);
    return n;
}
inline bool boolean(const std::string& v) {
    if (v == "true") return true;
    if (v == "false") return false;
    throw std::runtime_error("Settings boolean must be true or false");
}
// Shared by the v1 settings and v2 profile readers. Monitor/device is handled
// by each format separately so their accepted keys remain unchanged.
inline void set_field(Settings& s, const std::string& k, const std::string& v) {
    if (k == "shader")
        s.shader = v;
    else if (k == "fps")
        s.fps = number(v);
    else if (k == "scale")
        s.scale = number(v);
    else if (k == "hdr")
        s.hdr = boolean(v);
    else if (k == "high_precision_sdr")
        s.highPrecisionSDR = boolean(v);
    else if (k == "packed_hdr")
        s.packedHDR = boolean(v);
    else if (k == "adaptive_resolution")
        s.adaptiveResolution = boolean(v);
    else if (k == "pause")
        s.pause = boolean(v);
    else if (k == "recovery")
        s.recovery = boolean(v);
    else if (k == "pause_fullscreen")
        s.pauseFullscreen = boolean(v);
    else if (k == "pause_gpu")
        s.pauseGpu = boolean(v);
    else if (k == "pause_apps")
        s.pauseApps = v;
    else if (k == "gpu_budget")
        s.gpuBudget = number(v);
    else
        throw std::runtime_error("Unknown settings key: " + k);
}
inline void write_fields(std::ostream& out, const Settings& s, bool monitor = false) {
    out << "shader=" << s.shader << '\n';
    if (monitor) out << "monitor=" << s.monitor << '\n';
    out << "fps=" << s.fps << "\nscale=" << s.scale << "\nhdr=" << s.hdr << "\nhigh_precision_sdr=" << s.highPrecisionSDR << "\npacked_hdr=" << s.packedHDR << "\nadaptive_resolution=" << s.adaptiveResolution << "\npause=" << s.pause << "\nrecovery=" << s.recovery << "\npause_fullscreen=" << s.pauseFullscreen << "\npause_gpu=" << s.pauseGpu << "\npause_apps=" << s.pauseApps << "\ngpu_budget=" << s.gpuBudget << '\n';
}
// Semantic equality, not serialization or validation. Invalid edits must still
// be considered dirty; validation remains at the save/commit boundary.
inline bool same(const Settings& a, const Settings& b) {
    auto fields = [](const Settings& s) { return std::tie(s.shader, s.monitor, s.fps, s.scale, s.hdr, s.highPrecisionSDR, s.packedHDR, s.pause, s.recovery, s.adaptiveResolution, s.pauseFullscreen, s.pauseGpu, s.pauseApps, s.gpuBudget); };
    return fields(a) == fields(b);
}
inline Settings parse(std::string text) {
    if (text.size() > max_bytes) throw std::runtime_error("Settings exceeds 64 KiB");
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
    Settings s;
    std::istringstream input(text);
    std::string line;
    std::set<std::string> seen;
    unsigned n = 0;
    while (std::getline(input, line)) {
        ++n;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!utf8(line)) throw std::runtime_error("Invalid UTF-8 or control character in settings line " + std::to_string(n));
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error("Expected key=value in settings line " + std::to_string(n));
        auto k = line.substr(0, eq), v = line.substr(eq + 1);
        if (!seen.insert(k).second) throw std::runtime_error("Duplicate settings key: " + k);
        if (k == "version") {
            if (v != "1") throw std::runtime_error("Unsupported settings version");
        } else if (k == "monitor")
            s.monitor = v;
        else
            set_field(s, k, v);
    }
    if (!seen.count("version")) throw std::runtime_error("Settings version=1 is required");
    validate(s);
    return s;
}
inline std::string serialize(const Settings& s) {
    validate(s);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha << "version=1\n";
    write_fields(out, s, true);
    auto bytes = out.str();
    if (bytes.size() > max_bytes) throw std::runtime_error("Settings exceeds 64 KiB");
    return bytes;
}
inline Settings load(const std::filesystem::path& path) { return parse(swfile::read(path, max_bytes, "settings file")); }
inline std::filesystem::path resolve_shader(const Settings& s, const std::filesystem::path& config, const std::filesystem::path& exe) {
    if (s.shader.empty()) return exe / "shaders" / "aurora.hlsl";
    auto p = std::filesystem::u8path(s.shader);
    return p.is_absolute() ? p : (config.parent_path() / p).lexically_normal();
}
}

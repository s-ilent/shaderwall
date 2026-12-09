#pragma once
// Portable typed settings; TOML syntax is handled by toml++.
#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
#include <set>
#include <stdexcept>
#include <cstdint>
#include <cctype>
#include <algorithm>
#include <cstddef>
#include <string_view>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <tuple>
#include "performance_policy.h"
#include "refresh_policy.h"
#include "file_io.h"
#include "config_toml.h"
#include "parameter_toml.h"
#include "wallpaper_exposure.h"
#include "utf8_path.h"
namespace swsettings {
inline constexpr size_t max_bytes = 64 * 1024;
struct Settings {
    std::string shader, monitor = "primary";
    // auto prefers Direct3D 12 and falls back to Direct3D 11; the others pin a backend.
    std::string backend = "auto"; // monitor is primary or an OS monitor interface path.
    double fps = 20, scale = .5;
    bool hdr = true, pause = true, recovery = true; // Allow HDR when the OS enables it.
    bool highPrecisionSDR = false, packedHDR = true;
    bool adaptiveResolution = false;
    bool cursorInput = false;
    bool pauseFullscreen = false, pauseGpu = true;
    // Share of one GPU engine at which another application counts as contending.
    double pauseGpuThreshold = 15.0;
    std::string pauseApps;
    double gpuBudget = 0;
    swparam::Overrides parameters{};
    double exposureEV = 0;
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
// Profile syntax: "bundled:<id>" names an entry in the shipped catalogue. The
// id is resolved on every load, so a bundled shader update reaches existing
// profiles without rewriting them.
inline constexpr std::string_view bundled_prefix = "bundled:";
inline bool is_bundled(std::string_view value) { return value.rfind(bundled_prefix, 0) == 0; }
inline std::string_view bundled_id(std::string_view value) { return value.substr(bundled_prefix.size()); }
// The single canonical id rule. The catalogue, library, profile and screensaver
// schemas all call this, so an id cannot be legal in one file and rejected in
// another.
inline constexpr size_t maxBundledId = 32;
inline bool bundled_id_valid(std::string_view id) {
    if (id.empty() || id.size() > maxBundledId) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
inline void validate(const Settings& s) {
    swparam::validate_overrides(s.parameters);
    if (!swexposure::valid(s.exposureEV)) throw std::runtime_error("Wallpaper exposure must be -4..2 EV");
    if (!swrefresh::valid_fps(s.fps) || !std::isfinite(s.scale) || s.scale < .1 || s.scale > 1) throw std::runtime_error("Settings FPS must be 1..1000 and scale 0.1..1");
    if (!std::isfinite(s.pauseGpuThreshold) || s.pauseGpuThreshold <= 0 || s.pauseGpuThreshold > 100) throw std::runtime_error("GPU workload threshold must be 0..100 percent");
    if (!std::isfinite(s.gpuBudget) || s.gpuBudget < 0 || s.gpuBudget > 1000) throw std::runtime_error("GPU budget must be 0..1000 ms/s");
    if (!utf8(s.pauseApps)) throw std::runtime_error("Invalid UTF-8 in pause applications");
    (void)swperf::names(s.pauseApps);
    if (!utf8(s.shader) || !utf8(s.monitor) || s.monitor.empty()) throw std::runtime_error("Invalid UTF-8 or control character in settings path/monitor");
    if (s.monitor != "primary" && s.monitor.rfind("\\\\?\\", 0) != 0) throw std::runtime_error("Settings monitor must be primary or a monitor interface path (use --monitor N --save-settings)");
    // A bundled reference is an id into the shipped catalogue, never a path, so
    // its charset matches the catalogue's canonical ids.
    if (is_bundled(s.shader) && !bundled_id_valid(bundled_id(s.shader))) throw std::runtime_error("Invalid bundled shader id: " + std::string(bundled_id(s.shader)));
}
// TOML arrays at the storage boundary; the existing editor and CLI still use
// the same semicolon-delimited executable list internally.
inline std::string read_apps(const toml::node& n) {
    const auto* list = n.as_array();
    if (!list || list->size() > 64) throw std::runtime_error("pause_apps must be an array of at most 64 executable names");
    std::string out;
    for (const auto& item : *list) {
        auto name = swconfig::exact<std::string>(item, "pause_apps");
        if (name.empty() || name.find(';') != std::string::npos) throw std::runtime_error("Invalid pause application name");
        if (!out.empty()) out += ';';
        out += name;
        if (out.size() > 4096) throw std::runtime_error("Pause application list exceeds 4096 bytes");
    }
    (void)swperf::names(out);
    return out;
}
inline toml::array write_apps(const std::string& names) {
    toml::array a;
    for (const auto& n : swperf::names(names)) a.push_back(n);
    return a;
}
// Returns false when this build does not know the key, so a caller reading a
// newer file can ignore it instead of failing.
inline bool set_field(Settings& s, std::string_view key, const toml::node& n) {
    if (key == "shader")
        s.shader = swconfig::exact<std::string>(n, key);
    else if (key == "parameters")
        s.parameters = swparam::read_overrides(n);
    else if (key == "fps")
        s.fps = swconfig::number(n, key);
    else if (key == "scale")
        s.scale = swconfig::number(n, key);
    else if (key == "exposure_ev")
        s.exposureEV = swconfig::number(n, key);
    else if (key == "hdr")
        s.hdr = swconfig::exact<bool>(n, key);
    else if (key == "high_precision_sdr")
        s.highPrecisionSDR = swconfig::exact<bool>(n, key);
    else if (key == "packed_hdr")
        s.packedHDR = swconfig::exact<bool>(n, key);
    else if (key == "cursor_input")
        s.cursorInput = swconfig::exact<bool>(n, key);
    else if (key == "adaptive_resolution")
        s.adaptiveResolution = swconfig::exact<bool>(n, key);
    else if (key == "pause")
        s.pause = swconfig::exact<bool>(n, key);
    else if (key == "recovery")
        s.recovery = swconfig::exact<bool>(n, key);
    else if (key == "pause_fullscreen")
        s.pauseFullscreen = swconfig::exact<bool>(n, key);
    else if (key == "pause_gpu")
        s.pauseGpu = swconfig::exact<bool>(n, key);
    else if (key == "pause_gpu_threshold")
        s.pauseGpuThreshold = swconfig::number(n, key);
    else if (key == "pause_apps")
        s.pauseApps = read_apps(n);
    else if (key == "gpu_budget")
        s.gpuBudget = swconfig::number(n, key);
    else
        return false;
    return true;
}
inline toml::table write_fields(const Settings& s) {
    toml::table t;
    t.insert("shader", s.shader);
    t.insert("parameters", swparam::write_overrides(s.parameters));
    t.insert("fps", s.fps);
    t.insert("scale", s.scale);
    t.insert("exposure_ev", s.exposureEV);
    t.insert("hdr", s.hdr);
    t.insert("high_precision_sdr", s.highPrecisionSDR);
    t.insert("packed_hdr", s.packedHDR);
    t.insert("adaptive_resolution", s.adaptiveResolution);
    t.insert("cursor_input", s.cursorInput);
    t.insert("pause", s.pause);
    t.insert("recovery", s.recovery);
    t.insert("pause_fullscreen", s.pauseFullscreen);
    t.insert("pause_gpu", s.pauseGpu);
    t.insert("pause_gpu_threshold", s.pauseGpuThreshold);
    t.insert("pause_apps", write_apps(s.pauseApps));
    t.insert("gpu_budget", s.gpuBudget);
    return t;
}
// Semantic equality, not serialization or validation. Invalid edits must still
// be considered dirty; validation remains at the save/commit boundary.
inline bool same(const Settings& a, const Settings& b) {
    auto fields = [](const Settings& s) { return std::tie(s.shader, s.monitor, s.backend, s.fps, s.scale, s.exposureEV, s.hdr, s.highPrecisionSDR, s.packedHDR, s.pause, s.recovery, s.adaptiveResolution, s.pauseFullscreen, s.pauseGpu, s.pauseGpuThreshold, s.pauseApps, s.gpuBudget, s.cursorInput); };
    return fields(a) == fields(b) && swparam::same_overrides(a.parameters, b.parameters);
}
inline Settings parse(std::string text) {
    const auto t = swconfig::parse(text, max_bytes);
    swconfig::version(t, 1);
    Settings s;
    for (const auto& [key, n] : t) {
        if (key.str() == "version") continue;
        if (key.str() == "monitor")
            s.monitor = swconfig::exact<std::string>(n, key.str());
        else if (key.str() == "backend")
            s.backend = swconfig::exact<std::string>(n, key.str());
        else if (!set_field(s, key.str(), n))
            swconfig::unknown(key.str());
    }
    validate(s);
    return s;
}
inline std::string serialize(const Settings& s) {
    validate(s);
    auto t = write_fields(s);
    t.insert("version", 1);
    t.insert("monitor", s.monitor);
    t.insert("backend", s.backend);
    return swconfig::serialize(t, max_bytes);
}
inline Settings load(const std::filesystem::path& path) { return parse(swfile::read(path, max_bytes, "settings file")); }
// Without a catalogue the historical built-in default is used. The catalogue
// overload below is what the application and editor call; this one stays for
// portable tests and for callers that only need path arithmetic.
inline std::filesystem::path resolve_shader(const Settings& s, const std::filesystem::path& config, const std::filesystem::path& exe) {
    if (s.shader.empty()) return exe / "shaders" / "aurora.hlsl";
    if (is_bundled(s.shader)) return exe / "shaders" / "aurora.hlsl";
    auto p = std::filesystem::path(swutf8::widen(s.shader));
    return p.is_absolute() ? p : (config.parent_path() / p).lexically_normal();
}
// `default_shader` is the catalogue payload for this assignment's output mode,
// or empty when no catalogue was found; empty shader then keeps the built-in.
inline std::filesystem::path resolve_shader(const Settings& s, const std::filesystem::path& config, const std::filesystem::path& exe, const std::filesystem::path& default_shader, const std::filesystem::path& bundled_shader) {
    if (s.shader.empty()) return default_shader.empty() ? exe / "shaders" / "aurora.hlsl" : default_shader;
    if (is_bundled(s.shader)) {
        if (bundled_shader.empty()) throw std::runtime_error("Unknown bundled shader id: " + std::string(bundled_id(s.shader)));
        return bundled_shader;
    }
    auto p = std::filesystem::path(swutf8::widen(s.shader));
    return p.is_absolute() ? p : (config.parent_path() / p).lexically_normal();
}
}

#pragma once
#include "utf8_path.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace swrefresh {
inline constexpr double maxFps = 1000., fallbackHz = 60.;
inline bool valid_fps(double fps) noexcept { return std::isfinite(fps) && fps >= 1. && fps <= maxFps; }
inline bool known(double hz) noexcept { return std::isfinite(hz) && hz >= 1.; }
inline double rational(std::uint32_t numerator, std::uint32_t denominator) noexcept {
    const double hz = denominator ? double(numerator) / double(denominator) : 0.;
    return known(hz) ? hz : 0.;
}
inline double sanitize(double hz) noexcept { return known(hz) ? (std::min)(hz, maxFps) : fallbackHz; }
inline double effective(double requested, double hz) noexcept {
    return (std::min)(valid_fps(requested) ? requested : fallbackHz, sanitize(hz));
}
// Cloned targets share a source. Respect the slowest known refresh rate.
inline double merge(double a, double b) noexcept {
    if (!known(a)) return known(b) ? b : 0.;
    return known(b) ? (std::min)(a, b) : a;
}
inline std::string suffix(double hz) {
    if (!known(hz)) return {};
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::fixed << std::setprecision(2) << hz;
    auto value = text.str();
    while (!value.empty() && value.back() == '0') value.pop_back();
    if (!value.empty() && value.back() == '.') value.pop_back();
    return swutf8::bytes(u8" · ") + value + " Hz";
}
}

#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
namespace swexposure {
inline constexpr double minimumEV = -4, maximumEV = 2;
inline bool valid(double ev) noexcept { return std::isfinite(ev) && ev >= minimumEV && ev <= maximumEV; }
// Zero bits in legacy b7 padding decode to unity; the shader only needs an add and multiply.
inline uint32_t gain_delta_bits(double ev) {
    if (!valid(ev)) throw std::runtime_error("Wallpaper exposure must be -4..2 EV");
    const float delta = static_cast<float>(std::exp2(ev) - 1.0);
    uint32_t bits{};
    static_assert(sizeof(delta) == sizeof(bits));
    std::memcpy(&bits, &delta, sizeof(bits));
    return bits;
}
}

#pragma once
#include <string>
#include "display_color.h"
namespace swcolor {
inline DisplayInfo lut_bake_target(DisplayInfo display, unsigned slot) {
    auto key = lut_target(display);
    // Compute-only selector: bit 0 wide gamut, bit 1 quartic.
    key.padding[0] = (slot & 1u) | (slot >= 10 ? 2u : 0u);
    return key;
}
inline bool same_lut_bake_target(const DisplayInfo& a, const DisplayInfo& b) {
    return same_lut_target(a, b) && a.padding[0] == b.padding[0];
}
inline std::string lut_cache_key(const DisplayInfo& key) {
    // Exactly the rebake predicate: white, peak, HDR, input domain and shaper version.
    // Ignore presentation encoding, preview, headroom and struct padding.
    std::string bytes;
    auto append = [&](const auto& value) { bytes.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
    append(key.whiteNits);
    append(key.peakNits);
    append(key.hdr);
    append(key.padding[0]);
    return bytes;
}
}

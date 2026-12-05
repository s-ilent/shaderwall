#pragma once
#include "shader_parameters.h"
#include <algorithm>
namespace swparam {
// A snapshot is local to one controller iteration, never retained between iterations.
struct PointerSample {
    int32_t x = 0, y = 0;
    uint32_t buttons = 0;
    bool valid = false;
};
struct PointerCycle {
    bool sampled = false;
    PointerSample sample{};
    template <class Read>
    PointerSample get(bool allowed, Read&& read) {
        if (!allowed) return {};
        if (!sampled) {
            sample = read();
            sampled = true;
        }
        return sample;
    }
};
inline Cursor monitor_cursor(const PointerSample& sample, int32_t left, int32_t top, int32_t right, int32_t bottom, uint32_t w, uint32_t h) noexcept {
    return cursor_at(sample.x, sample.y, left, top, right, bottom, w, h, sample.buttons, sample.valid);
}
// UI pointer coordinates are continuous rather than integer pixel indices.
inline Cursor preview_cursor_at(float x, float y, float left, float top, float width, float height, uint32_t w, uint32_t h, uint32_t buttons, bool hovered) noexcept {
    if (!hovered || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(left) || !std::isfinite(top) || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0 || !w || !h) return {};
    const double u = (double(x) - left) / width, v = (double(y) - top) / height;
    if (u < 0 || u >= 1 || v < 0 || v >= 1) return {};
    // y=0 at the lower edge; top edge is just inside the render extent.
    const float fx = (std::min)(float(u * w), std::nextafter(float(w), 0.f));
    const float fy = (std::min)(float((1 - v) * h), std::nextafter(float(h), 0.f));
    return {fx, fy, 1, buttons & 7u};
}
}

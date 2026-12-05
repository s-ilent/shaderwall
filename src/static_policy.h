#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
namespace swstatic {
// D3DReflect implementations need not reject stripped containers. Require a bounded RDEF chunk.
inline bool has_rdef(const void* code, std::size_t bytes) noexcept {
    if (!code || bytes < 32) return false;
    const auto* b = static_cast<const unsigned char*>(code);
    auto u32 = [&](std::size_t i) { return uint32_t(b[i]) | (uint32_t(b[i + 1]) << 8) | (uint32_t(b[i + 2]) << 16) | (uint32_t(b[i + 3]) << 24); };
    if (std::memcmp(b, "DXBC", 4) != 0 || u32(24) != bytes) return false;
    auto n = u32(28);
    if (!n || n > (bytes - 32) / 4) return false;
    for (uint32_t i = 0; i < n; ++i) {
        auto o = u32(32 + std::size_t(i) * 4);
        if (o < 32 + std::size_t(n) * 4 || o > bytes - 8) return false;
        auto len = u32(std::size_t(o) + 4);
        if (len > bytes - o - 8) return false;
        if (std::memcmp(b + o, "RDEF", 4) == 0) return len >= 16;
    }
    return false;
}

// Only constant ranges wholly within known immutable ABI fields can be proven static.
// Resolution xyz in b0, channel resolutions in b2, display block b7.
// The host invalidates the static latch when the presentation target changes.
constexpr bool immutable_range(unsigned slot, unsigned offset, unsigned size) noexcept {
    return size != 0 && ((slot == 0 && offset < 12 && size <= 12 - offset) || (slot == 2 && offset >= 16 && offset < 80 && size <= 80 - offset) || (slot == 7 && offset < 32 && size <= 32 - offset));
}
// History is a dependency even when a shader has no animated uniforms.
constexpr bool history_edge(unsigned consumer, unsigned producer) noexcept { return producer >= consumer; }
struct Latch {
    bool renderOnce = false, presented = false;
    void loaded(bool isStatic) noexcept {
        renderOnce = isStatic;
        presented = false;
    }
    bool needs_frame(bool continuous = false) const noexcept { return continuous || !renderOnce || !presented; }
    void presented_ok() noexcept { presented = true; }
};
}

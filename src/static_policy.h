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
    return size != 0 && ((slot == 0 && offset < 12 && size <= 12 - offset) || (slot == 2 && offset >= 16 && offset < 80 && size <= 80 - offset) || (slot == 7 && offset < 32 && size <= 32 - offset) ||
                            // b5 is the host animation block: the integrated phase and the
                            // independent wall clock. Both are host-owned, and a shader that
                            // reads one is continuous by declaration, so it is not proof of a
                            // per-frame dependency the host does not control.
                            (slot == 5 && offset < 16 && size <= 16 - offset));
}

// The colour LUT the host owns. The HDR footer binds a 3D texture and its
// sampler at a fixed pair of registers: t10/s10 for Rec.709, t11/s11 for a wide
// gamut. These are the only texture/sampler bindings a single-pass shader may
// carry that are not artwork dependencies, because the host bakes and binds them
// for the current target and re-arms the latch when that target changes.
//
// This is an explicit allow-list, not a register range: an unrelated texture
// parked at t8, t9 or t12 is still a dependency the host does not own, and must
// keep the shader continuous. The legacy logarithmic LUTs lived at t8/s8 and
// t9/s9; accepting 8-11 broadly would let any texture in that window pass as
// host-owned and silently freeze a shader that never stops changing.
constexpr bool host_lut_slot(unsigned slot) noexcept { return slot == 10 || slot == 11; }
// A graph pass owns its own channel textures at t3..t6, so a graph may not also
// claim the LUT pair; this keeps the two allow-lists from overlapping.
constexpr bool host_lut_binding(unsigned slot, bool is_sampler, bool is_texture3d, bool graph) noexcept {
    if (graph) return false;
    if (!host_lut_slot(slot)) return false;
    return is_sampler || is_texture3d;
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

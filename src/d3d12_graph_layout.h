#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <cstring>
namespace sw12 {
struct GraphLayout {
    static constexpr unsigned frames = 2, passes = 5, blocks = 6, alignment = 256;
    static constexpr unsigned registers[blocks]{0, 1, 2, 3, 4, 7};
    static constexpr size_t bytes = frames * passes * blocks * alignment;
    static constexpr size_t offset(unsigned frame, unsigned pass, unsigned block) {
        return ((size_t(frame) * passes + pass) * blocks + block) * alignment;
    }
    static void write(unsigned char* data, unsigned frame, unsigned pass, unsigned block, const void* source, size_t n) {
        if (!data || frame >= frames || pass >= passes || block >= blocks || n > alignment || (n && !source)) throw std::runtime_error("Invalid graph constant upload");
        auto* dst = data + offset(frame, pass, block);
        std::memset(dst, 0, alignment);
        if (n) std::memcpy(dst, source, n);
    }
};
constexpr unsigned mip_count(unsigned w, unsigned h, bool mips) {
    unsigned n = 1;
    while (mips && (w > 1 || h > 1)) {
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
        ++n;
    }
    return n;
}
constexpr unsigned subresource(unsigned mip, unsigned slice, unsigned levels) { return slice * levels + mip; }
struct GraphBudget {
    static constexpr uint64_t limit = 512ull * 1024 * 1024;
    uint64_t used = 0;
    void add(unsigned w, unsigned h, unsigned bpp, unsigned slices, bool mips) {
        if (!w || !h || w > 16384 || h > 16384 || !bpp || bpp > 16 || !slices || slices > 33) throw std::runtime_error("Invalid graph texture extent");
        uint64_t n = 0;
        for (;;) {
            n += uint64_t(w) * h * bpp * slices;
            if (!mips || (w == 1 && h == 1)) break;
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
        }
        if (n > limit - used) throw std::runtime_error("Graph exceeds 512 MiB texture budget");
        used += n;
    }
};
}

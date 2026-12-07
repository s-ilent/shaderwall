#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace sw12 {
// Bit positions identify NativeLayout blocks, not HLSL register numbers.
// The register order and the upload ABI do not change.
struct NativeRootLayout {
    static constexpr unsigned fullMask = 31;
    static constexpr std::array<unsigned, 5> registers{0, 1, 3, 4, 7};
    unsigned mask = fullMask;
    bool lut = false;
    std::array<unsigned, 5> blocks{};
    unsigned count = 0;
    constexpr NativeRootLayout(unsigned used = fullMask, bool useLut = false) : mask(used & fullMask), lut(useLut) {
        for (unsigned i = 0; i < registers.size(); ++i)
            if (mask & (1u << i)) blocks[count++] = i;
    }
    constexpr unsigned key() const noexcept { return mask | (lut ? 32u : 0u); }
    constexpr unsigned parameters() const noexcept { return count + (lut ? 1u : 0u); }
    constexpr unsigned dwords() const noexcept { return count * 2 + (lut ? 1u : 0u); }
};
constexpr NativeRootLayout native_root_layout(bool enabled, bool frame, bool date, bool parameters, bool cursor, bool display, bool lut) noexcept {
    return NativeRootLayout(enabled ? (unsigned(frame) | (unsigned(date) << 1) | (unsigned(parameters) << 2) |
                                          (unsigned(cursor) << 3) | (unsigned(display) << 4))
                                    : NativeRootLayout::fullMask,
        lut);
}
}

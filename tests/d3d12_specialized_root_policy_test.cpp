#include "d3d12_specialized_root_policy.h"
#include <cassert>
#include <iostream>
int main() {
    unsigned checks = 0;
    auto expect = [&](bool v) { if (!v) throw "Root layout mismatch"; ++checks; };
    bool keys[128]{};
    for (unsigned mask = 0; mask < 64; ++mask)
        for (unsigned lut = 0; lut < 2; ++lut) {
            const auto r = sw12::native_root_layout(true, mask & 1, mask & 2, mask & 4, mask & 8, mask & 16, mask & 32, lut);
            expect(r.mask == mask && r.lut == bool(lut));
            expect(r.key() < 128 && !keys[r.key()]);
            keys[r.key()] = true;
            unsigned slot = 0;
            for (unsigned block = 0; block < 6; ++block)
                if (mask & (1u << block)) expect(r.blocks[slot++] == block);
            expect(r.count == slot && r.parameters() == slot + lut && r.dwords() == 2 * slot + lut);
            const auto full = sw12::native_root_layout(false, mask & 1, mask & 2, mask & 4, mask & 8, mask & 16, mask & 32, lut);
            expect(full.mask == 63 && full.count == 6 && full.key() == 63 + 64 * lut && full.parameters() == 6 + lut);
            for (unsigned i = 0; i < 6; ++i) expect(full.blocks[i] == i);
        }
    for (bool k : keys) expect(k);
    constexpr sw12::NativeRootLayout empty(0, false);
    static_assert(empty.parameters() == 0 && empty.dwords() == 0);
    std::cout << "PASS: " << checks << " assertions across 128 compact layouts\n";
}

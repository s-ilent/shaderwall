#include "d3d12_specialized_root_policy.h"
#include <cassert>
#include <iostream>
int main() {
    unsigned checks = 0;
    auto expect = [&](bool v) { if (!v) throw "Root layout mismatch"; ++checks; };
    bool keys[64]{};
    for (unsigned mask = 0; mask < 32; ++mask)
        for (unsigned lut = 0; lut < 2; ++lut) {
            const auto r = sw12::native_root_layout(true, mask & 1, mask & 2, mask & 4, mask & 8, mask & 16, lut);
            expect(r.mask == mask && r.lut == bool(lut));
            expect(r.key() < 64 && !keys[r.key()]);
            keys[r.key()] = true;
            unsigned slot = 0;
            for (unsigned block = 0; block < 5; ++block)
                if (mask & (1u << block)) expect(r.blocks[slot++] == block);
            expect(r.count == slot && r.parameters() == slot + lut && r.dwords() == 2 * slot + lut);
            const auto full = sw12::native_root_layout(false, mask & 1, mask & 2, mask & 4, mask & 8, mask & 16, lut);
            expect(full.mask == 31 && full.count == 5 && full.key() == 31 + 32 * lut && full.parameters() == 5 + lut);
            for (unsigned i = 0; i < 5; ++i) expect(full.blocks[i] == i);
        }
    for (bool k : keys) expect(k);
    constexpr sw12::NativeRootLayout empty(0, false);
    static_assert(empty.parameters() == 0 && empty.dwords() == 0);
    std::cout << "PASS: " << checks << " assertions across 64 compact layouts\n";
}

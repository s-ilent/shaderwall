#include "d3d12_editor_policy.h"
#include <cassert>
#include <iostream>
int main() {
    sw12::DescriptorSlots<128> slots;
    for (unsigned n = 0; n < 1000; ++n) {
        std::array<sw12::DescriptorSlots<128>::Token, 128> tokens{};
        for (size_t i = 0; i < tokens.size(); ++i) {
            tokens[i] = slots.acquire();
            assert(tokens[i].index == i);
            assert(slots.count() == i + 1);
        }
        bool full = false;
        try {
            (void)slots.acquire();
        } catch (const std::runtime_error&) {
            full = true;
        }
        assert(full);
        for (auto t : tokens) {
            assert(slots.release(t));
            assert(!slots.release(t));
        }
        auto fresh = slots.acquire();
        assert(!slots.release(tokens[0]));
        assert(slots.release(fresh));
        assert(!slots.count());
    }
    for (size_t i = 0; i < 4096; ++i) assert(sw12::descriptor_index(4096, 4096 + i * 32, 32, 4096) == i);
    for (auto bad : {uint64_t(4095), uint64_t(4097), uint64_t(4096 + 4096 * 32)}) {
        bool rejected = false;
        try {
            (void)sw12::descriptor_index(4096, bad, 32, 4096);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
    }
    std::cout << "editor descriptor policy PASS\n";
}

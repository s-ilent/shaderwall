#include "d3d12_native_layout.h"
#include <array>
#include <cassert>
#include <iostream>

using sw12::NativeLayout;
int main() {
    using L = NativeLayout;
    std::array<unsigned char, L::bytes> upload;
    upload.fill(0xcd);
    std::array<unsigned char, 32> frame{}, display{};
    std::array<unsigned char, 16> date{}, cursor{}, animation{};
    std::array<unsigned char, 256> parameters{};
    frame.fill(1);
    date.fill(2);
    parameters.fill(3);
    cursor.fill(4);
    animation.fill(5);
    display.fill(6);
    L::write(upload.data(), 1, frame.data(), date.data(), parameters.data(), parameters.size(), cursor.data(), animation.data(), display.data());
    for (size_t i = 0; i < L::stride; ++i) assert(upload[i] == 0xcd);
    for (size_t i = 0; i < L::Count; ++i) {
        const auto offset = L::offset(1, static_cast<L::Block>(i));
        assert(offset % 256 == 0);
        assert(upload[offset] == i + 1);
    }
    assert(L::registers[0] == 0 && L::registers[1] == 1 && L::registers[2] == 3 && L::registers[3] == 4 && L::registers[4] == 5 && L::registers[5] == 7);
    const auto snapshot = upload;
    L::write(upload.data(), 0, frame.data(), date.data(), parameters.data(), 16, cursor.data(), animation.data(), display.data());
    for (size_t i = L::stride; i < L::bytes; ++i) assert(upload[i] == snapshot[i]);
    for (size_t i = 0; i < 256; ++i) assert(upload[L::offset(0, L::Parameters) + i] == (i < 16 ? 3 : 0));
    L::write(upload.data(), 0, frame.data(), date.data(), nullptr, 0, cursor.data(), animation.data(), display.data());
    for (size_t i = 0; i < 256; ++i) assert(upload[L::offset(0, L::Parameters) + i] == 0);
    for (auto invalid : {0, 1, 2}) {
        bool rejected = false;
        try {
            L::write(upload.data(), invalid == 0 ? 2 : 0, frame.data(), date.data(), invalid == 1 ? nullptr : parameters.data(), invalid == 2 ? 257 : 1, cursor.data(), animation.data(), display.data());
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
    }
    std::cout << "PASS: D3D12 native CBV layout, alignment, frame isolation, parameter zeroing and bounds\n";
}

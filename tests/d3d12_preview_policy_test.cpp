#include "d3d12_preview_policy.h"
#include <array>
#include <cassert>
#include <iostream>
#include <vector>
int main() {
    unsigned checks = 0;
    for (unsigned w : {1u, 3u, 63u, 64u, 65u, 320u})
        for (unsigned h : {1u, 2u, 7u, 180u}) {
            const size_t row = w * 4, pitch = (row + 255) & ~size_t(255), offset = 512, bytes = offset + (h - 1) * pitch + row;
            std::vector<unsigned char> b(bytes, 0xdd);
            for (unsigned y = 0; y < h; ++y)
                for (size_t x = 0; x < row; ++x) b[offset + y * pitch + x] = static_cast<unsigned char>((y * 17 + x * 11) % 251);
            const auto rgba = sw12::preview_rgba(b.data(), b.size(), offset, pitch, w, h);
            assert(rgba.size() == row * h);
            ++checks;
            for (unsigned y = 0; y < h; ++y)
                for (size_t x = 0; x < row; ++x) {
                    assert(static_cast<unsigned char>(rgba[y * row + x]) == b[offset + y * pitch + x]);
                    ++checks;
                }
            bool failed = false;
            try {
                (void)sw12::preview_rgba(b.data(), b.size() - 1, offset, pitch, w, h);
            } catch (const std::runtime_error&) {
                failed = true;
            }
            assert(failed);
            ++checks;
        }
    std::array<unsigned char, 4> p{255, 0, 127, 255};
    assert(sw12::preview_rgba(p.data(), 4, 0, 4, 1, 1) == std::string(reinterpret_cast<const char*>(p.data()), 4));
    ++checks;
    for (auto offset : {size_t(5), size_t(-1)}) {
        bool failed = false;
        try {
            (void)sw12::preview_rgba(p.data(), 4, offset, 4, 1, 1);
        } catch (const std::runtime_error&) {
            failed = true;
        }
        assert(failed);
        ++checks;
    }
    std::cout << checks << " preview assertions passed\n";
}

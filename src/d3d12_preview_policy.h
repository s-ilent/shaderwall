#pragma once
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
namespace sw12 {
// D3D12 copy footprints can pad each row; the library's thumbnail wire format
// is tightly packed RGBA8, not BGRA and not a padded footprint.
inline std::string preview_rgba(const void* mapped, size_t available, size_t offset, size_t pitch, unsigned w, unsigned h) {
    if (!mapped || !w || !h || w > 4096 || h > 4096) throw std::runtime_error("Invalid preview extent");
    const size_t row = size_t(w) * 4;
    if (pitch < row || offset > available || row > available - offset || (h > 1 && pitch > (available - offset - row) / (h - 1))) throw std::runtime_error("Invalid preview footprint");
    std::string result(row * h, '\0');
    const auto* src = static_cast<const char*>(mapped) + offset;
    for (unsigned y = 0; y < h; ++y) std::memcpy(result.data() + y * row, src + y * pitch, row);
    return result;
}
}

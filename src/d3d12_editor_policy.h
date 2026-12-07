#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
namespace sw12 {
// Generation-tagged slots: stale/double releases cannot free a recycled SRV.
template <size_t N>
class DescriptorSlots {
    struct Slot {
        uint64_t generation = 0;
        bool live = false;
    };
    std::array<Slot, N> slots{};
    size_t used = 0;

  public:
    struct Token {
        size_t index;
        uint64_t generation;
    };
    Token acquire() {
        for (size_t i = 0; i < N; ++i)
            if (!slots[i].live && slots[i].generation != UINT64_MAX) {
                slots[i].live = true;
                ++used;
                return {i, ++slots[i].generation};
            }
        throw std::runtime_error("Editor descriptor capacity exhausted");
    }
    bool release(Token t) noexcept {
        if (t.index >= N || !slots[t.index].live || slots[t.index].generation != t.generation) return false;
        slots[t.index].live = false;
        --used;
        return true;
    }
    size_t count() const noexcept { return used; }
};
inline size_t descriptor_index(uint64_t base, uint64_t handle, size_t stride, size_t count) {
    if (!stride || handle < base || (handle - base) % stride || (handle - base) / stride >= count)
        throw std::runtime_error("Foreign or unaligned editor descriptor");
    return static_cast<size_t>((handle - base) / stride);
}
}

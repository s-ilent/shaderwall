#pragma once
#include <cstdint>
#include <limits>
namespace sw12 {
// Addresses are identities, not owners. The renderer retains the corresponding
// pipeline, LUT and timing objects until the recorded list is reset or destroyed.
struct ReplayKey {
    const void* pipeline = nullptr;
    const void* lut = nullptr;
    const void* timing = nullptr; // null for an uninstrumented list
    const void* target = nullptr;
    const void* graph = nullptr;
    unsigned parity = 0;
    bool operator==(const ReplayKey& b) const noexcept {
        return pipeline == b.pipeline && lut == b.lut && timing == b.timing && target == b.target && graph == b.graph && parity == b.parity;
    }
};
inline bool replay_ready(uint64_t completed, uint64_t last, bool recording, bool dead) noexcept {
    return completed != std::numeric_limits<uint64_t>::max() && !recording && !dead && completed >= last;
}
struct ReplayPolicy {
    ReplayKey key{};
    bool valid = false;
    bool matches(const ReplayKey& next) const noexcept { return valid && key == next; }
    void reset() noexcept {
        valid = false;
        key = {};
    }
    void recorded(const ReplayKey& next) noexcept {
        key = next;
        valid = true;
    }
};
}

#pragma once
#include <cstdint>
namespace sw12 {
// No history means all frames have the same resource topology. Otherwise
// parity selects both the write texture and all earlier/later read edges.
constexpr unsigned graph_replay_parity(bool history, uint32_t frame) noexcept {
    return history ? frame & 1u : 0u;
}
constexpr bool graph_replay_eligible(bool enabled, bool initialized, bool bake, bool timingAvailable) noexcept {
    return enabled && initialized && !bake && timingAvailable;
}
}

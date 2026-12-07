#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
namespace sw12 {
// A bounded retirement set: resources referenced by each submitted frame stay
// alive until its fence completes. A failed submission retains its leases
// until renderer destruction, rather than guessing that execution stopped.
template <class T, std::size_t N>
class FrameLeases {
    static constexpr auto unsealed = std::numeric_limits<uint64_t>::max();
    struct Slot {
        uint64_t fence = 0;
        T resources{};
    };
    std::array<Slot, N> slots{};

  public:
    bool pending() const noexcept {
        for (const auto& s : slots)
            if (s.fence) return true;
        return false;
    }
    void collect(uint64_t completed) noexcept {
        // UINT64_MAX means device removal, not successful completion.
        if (completed == unsealed) return;
        for (auto& s : slots)
            if (s.fence && s.fence != unsealed && s.fence <= completed) s = {};
    }
    void hold(std::size_t index, T resources) {
        auto& s = slots.at(index);
        if (s.fence) throw std::logic_error("D3D12 frame leases still in use");
        s.resources = std::move(resources);
        s.fence = unsealed;
    }
    void submitted(std::size_t index, uint64_t fence) {
        auto& s = slots.at(index);
        if (s.fence != unsealed || !fence || fence == unsealed) throw std::logic_error("Invalid D3D12 frame lease fence");
        s.fence = fence;
    }
};
}

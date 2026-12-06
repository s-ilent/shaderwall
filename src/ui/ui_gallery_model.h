#pragma once
// Portable grid layout and bounded value residency. The key is a template
// parameter, so a host can key thumbnails by any ordered type it likes.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
namespace swui {
struct GridLayout {
    std::size_t columns = 1;
    float width = 1;
};
inline GridLayout grid_layout(float available, float gap, float desired) {
    if (!std::isfinite(available) || !std::isfinite(gap) || !std::isfinite(desired) || available <= 0 || gap < 0 || desired <= 0) return {};
    // Double arithmetic and clamp before converting to an integer.
    auto n = static_cast<std::size_t>(std::clamp(std::floor((double(available) + gap) / (double(desired) + gap)), 1., 6.));
    return {n, std::max(1.f, (available - float(n - 1) * gap) / float(n))};
}
inline std::size_t grid_rows(std::size_t count, std::size_t columns) { return columns ? count / columns + (count % columns != 0 ? 1u : 0u) : 0; }
// A slot contains a value even if loading failed (negative cache). nullptr means
// deferred, not failed. Slots touched this frame cannot be evicted before the
// renderer submits its draw data. Invalidation is deferred to the next frame.
template <class Key, class Value>
class Cache {
    struct Slot {
        Value value;
        std::uint64_t touched;
        bool stale = false;
    };
    std::map<Key, Slot> slots;
    std::uint64_t epoch = 0;
    std::size_t loads = 0;

  public:
    std::size_t capacity = 48, uploadsPerFrame = 4;
    void begin_frame() {
        ++epoch;
        loads = 0;
        for (auto it = slots.begin(); it != slots.end();) {
            if (it->second.stale)
                it = slots.erase(it);
            else
                ++it;
        }
    }
    void invalidate(const Key& key) {
        auto it = slots.find(key);
        if (it != slots.end()) it->second.stale = true;
    }
    // Only call at the start of a frame, before issuing any draw commands.
    void clear() { slots.clear(); }
    std::size_t size() const { return slots.size(); }
    std::size_t attempted() const { return loads; }
    template <class Loader>
    const Value* get(const Key& key, Loader&& loader) {
        auto found = slots.find(key);
        if (found != slots.end()) {
            found->second.touched = epoch;
            return std::addressof(found->second.value);
        }
        if (loads >= uploadsPerFrame) return nullptr;
        if (slots.size() >= capacity) {
            auto victim = slots.end();
            for (auto it = slots.begin(); it != slots.end(); ++it)
                if (it->second.touched != epoch && (victim == slots.end() || it->second.touched < victim->second.touched)) victim = it;
            if (victim == slots.end()) return nullptr;
            slots.erase(victim);
        }
        ++loads;
        auto result = slots.emplace(key, Slot{loader(key), epoch, false});
        return std::addressof(result.first->second.value);
    }
};
}

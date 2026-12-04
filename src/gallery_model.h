#pragma once
// Editor-only, portable gallery layout/filtering and bounded thumbnail residency.
#include "library_model.h"
#include <map>
#include <memory>
#include <cstdint>
#include <cmath>
namespace swgallery {
inline constexpr size_t cacheCapacity = 48, uploadsPerFrame = 4;
enum class Mode { all,
    sdr,
    hdr };
inline std::string fold(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
inline std::vector<size_t> filtered(const std::vector<swlibrary::Entry>& entries, const std::string& query, Mode mode) {
    const auto needle = fold(query);
    std::vector<size_t> out;
    out.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if ((mode == Mode::hdr && !e.hdr) || (mode == Mode::sdr && e.hdr)) continue;
        if (fold(e.title).find(needle) != std::string::npos) out.push_back(i);
    }
    return out;
}
struct Layout {
    size_t columns = 1;
    float width = 1;
};
inline Layout layout(float available, float gap, float desired) {
    if (!std::isfinite(available) || !std::isfinite(gap) || !std::isfinite(desired) || available <= 0 || gap < 0 || desired <= 0) return {};
    // Double arithmetic and clamp before converting to an integer.
    auto n = static_cast<size_t>(std::clamp(std::floor((double(available) + gap) / (double(desired) + gap)), 1., 6.));
    return {n, std::max(1.f, (available - float(n - 1) * gap) / float(n))};
}
inline size_t rows(size_t count, size_t columns) { return columns ? count / columns + (count % columns != 0 ? 1u : 0u) : 0; }
// A slot contains a value even if loading failed (negative cache). nullptr means
// deferred, not failed. Slots touched this frame cannot be evicted before ImGui
// submits its draw data. Invalidation is likewise deferred to the next frame.
template <class Value>
class Cache {
    struct Slot {
        Value value;
        std::uint64_t touched;
        bool stale = false;
    };
    std::map<swlibrary::fs::path, Slot> slots;
    std::uint64_t epoch = 0;
    size_t loads = 0;

  public:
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
    void invalidate(const swlibrary::fs::path& key) {
        auto it = slots.find(key);
        if (it != slots.end()) it->second.stale = true;
    }
    // Only call at the start of a frame, before issuing any draw commands.
    void clear() { slots.clear(); }
    size_t size() const { return slots.size(); }
    size_t attempted() const { return loads; }
    template <class Loader>
    const Value* get(const swlibrary::fs::path& key, Loader&& loader) {
        auto found = slots.find(key);
        if (found != slots.end()) {
            found->second.touched = epoch;
            return std::addressof(found->second.value);
        }
        if (loads >= uploadsPerFrame) return nullptr;
        if (slots.size() >= cacheCapacity) {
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

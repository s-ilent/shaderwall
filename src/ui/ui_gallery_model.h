#pragma once
// Portable grid layout and bounded value residency. The key is a template
// parameter, so a host can key thumbnails by any ordered type it likes.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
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
// What the card needs to draw one entry, and what the picker needs to match it.
}

namespace swgallery {
struct ItemView {
    // Stable identity for the ImGui ID, unique within the list.
    std::string key;
    // Literal display text; a title containing ## is not an ImGui identifier.
    std::string title;
    // Secondary line, for example "HDR · SWP". Empty draws nothing.
    std::string detail;
    // Lower-case search text, or empty to match by title only.
    std::string search;
    // Filter tag, or empty to be shown under every filter. The host's toolbar
    // supplies the tag for the selected filter; the layer never interprets it.
    std::string filter;
};
using ItemList = std::vector<ItemView>;
// An empty filter tag matches every selection. Comparison ignores case.
inline bool matches(const ItemView& item, const std::string& filter) {
    if (item.filter.empty() || filter.empty()) return true;
    if (item.filter.size() != filter.size()) return false;
    for (std::size_t i = 0; i < filter.size(); ++i) {
        const char a = item.filter[i] >= 'A' && item.filter[i] <= 'Z' ? static_cast<char>(item.filter[i] - 'A' + 'a') : item.filter[i];
        const char b = filter[i] >= 'A' && filter[i] <= 'Z' ? static_cast<char>(filter[i] - 'A' + 'a') : filter[i];
        if (a != b) return false;
    }
    return true;
}
// Indices whose title or search text contains the folded query and whose filter
// tag matches. An empty query or filter matches everything.
inline std::vector<std::size_t> filtered(const ItemList& entries, const std::string& query, const std::string& filter = {}) {
    std::string needle;
    needle.reserve(query.size());
    for (char c : query) needle.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    std::vector<std::size_t> out;
    out.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if (!matches(e, filter)) continue;
        const std::string& haystack = e.search.empty() ? e.title : e.search;
        std::string folded;
        folded.reserve(haystack.size());
        for (char c : haystack) folded.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
        if (folded.find(needle) != std::string::npos) out.push_back(i);
    }
    return out;
}
}

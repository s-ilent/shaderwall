#pragma once
// Editor layout contract. Logical dimensions are converted exactly once by the
// adapter. No widget is allowed to invent its own margin or breakpoint.
#include <algorithm>
#include <cmath>
#include <vector>
namespace swui {
struct Metrics {
    float font = 14, heading = 18, margin = 8, gap = 6, rowGap = 3, padX = 7, padY = 3,
          radius = 3, sectionGap = 9, fieldMin = 112, fieldMax = 320, labelMax = 172,
          numericWidth = 64, thumbnail = 148;
};
inline Metrics metrics(bool compact) {
    Metrics m;
    if (compact) {
        m.rowGap = 2;
        m.padY = 2;
        m.margin = 7;
        m.sectionGap = 7;
    }
    return m;
}
struct Item {
    float min, preferred, grow = 0;
};
struct Placement {
    size_t line;
    float x, width;
};
// A measured row: flexible items shrink to their minima, then wrap as whole
// items. Extra space goes only to items requesting it. Never overflow a row.
inline std::vector<Placement> flow(float available, float gap, const std::vector<Item>& items) {
    available = std::max(1.f, available);
    gap = std::max(0.f, gap);
    std::vector<Placement> out(items.size());
    size_t line = 0;
    for (size_t begin = 0; begin < items.size();) {
        size_t end = begin;
        float minimum = 0;
        while (end < items.size()) {
            float w = std::clamp(items[end].min, 1.f, available);
            float next = minimum + (end > begin ? gap : 0) + w;
            if (end > begin && next > available + .001f) break;
            minimum = next;
            ++end;
        }
        float free = std::max(0.f, available - minimum), want = 0, grow = 0;
        for (size_t i = begin; i < end; ++i) {
            float m = std::clamp(items[i].min, 1.f, available);
            want += std::max(0.f, items[i].preferred - m);
            grow += std::max(0.f, items[i].grow);
        }
        float preferredSpace = std::min(free, want), extra = free - preferredSpace, x = 0;
        for (size_t i = begin; i < end; ++i) {
            float m = std::clamp(items[i].min, 1.f, available);
            float w = m + (want > 0 ? preferredSpace * std::max(0.f, items[i].preferred - m) / want : 0) + (grow > 0 ? extra * std::max(0.f, items[i].grow) / grow : 0);
            w = std::min(w, std::max(1.f, available - x));
            out[i] = {line, x, w};
            x += w + gap;
        }
        begin = end;
        ++line;
    }
    return out;
}
struct FormLayout {
    bool stacked;
    float label, field;
};
inline FormLayout form_layout(float available, float widest, float scale, const Metrics& m) {
    available = std::max(1.f, available);
    scale = std::max(.1f, scale);
    const float label = std::min(widest, m.labelMax * scale), gap = m.gap * scale;
    const bool stack = available < label + gap + m.fieldMin * scale;
    return {stack, stack ? available : label, stack ? available : std::min(m.fieldMax * scale, available - label - gap)};
}
}

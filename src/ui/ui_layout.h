#pragma once
// Editor layout contract. Logical dimensions are converted exactly once by the
// adapter. No widget is allowed to invent its own margin or breakpoint.
#include <algorithm>
#include <cmath>
#include <vector>
namespace swui {
struct Metrics {
    // Logical base size. ImGui draws at FontSizeBase * FontScaleMain * FontScaleDpi
    // and bakes glyphs on demand, so this is the only place the body size is set.
    float font = 16, heading = 20, margin = 16, gap = 8, rowGap = 6, padX = 8, padY = 4,
          radius = 4, sectionGap = 12, fieldMin = 112, fieldMax = 320, labelMax = 172,
          numericWidth = 64, thumbnail = 148;
};
inline Metrics metrics(bool compact) {
    Metrics m;
    if (compact) {
        m.rowGap = 4;
        m.padY = 3;
        m.margin = 12;
        m.gap = 6;
        m.radius = 3;
        m.sectionGap = 8;
        // Control heights and type sizes follow the density too, so a compact
        // layout is genuinely smaller rather than merely tighter.
        m.font = 14;
        m.heading = 18;
        m.fieldMin = 96;
        m.fieldMax = 280;
        m.labelMax = 150;
        m.thumbnail = 128;
    }
    return m;
}
// The density in force for the current frame. The style adapter sets this when
// it applies a Style, so widgets that measure themselves do not need the
// preference document threaded through every call. One context per process is
// assumed, as it already is for the font handle.
inline bool& compact_density() {
    static bool compact = false;
    return compact;
}
// Metrics for the density currently applied.
inline Metrics metrics() { return metrics(compact_density()); }
// Preserve the sidebar at narrow widths without starving the page of space.
inline float sidebar_width(float available, float scale) {
    available = std::max(1.f, available);
    scale = std::max(.1f, scale);
    return std::max(1.f, std::min(available * .36f, std::clamp(available * .25f, 168.f * scale, 232.f * scale)));
}
struct NumericLayout {
    float slider, number;
};
inline NumericLayout numeric_layout(float width, float gap, float scale) {
    width = std::max(1.f, width);
    gap = std::max(0.f, gap);
    scale = std::max(.1f, scale);
    const float number = 88.f * scale;
    if (width < number + gap + 70.f * scale) return {0.f, width};
    return {width - number - gap, number};
}
struct NavigationRow {
    float padding, icon, textX, textWidth;
};
inline NavigationRow navigation_row(float width, float scale) {
    width = std::max(1.f, width);
    scale = std::max(.1f, scale);
    const float pad = std::min(7.f * scale, width * .12f);
    const float icon = width >= 88.f * scale ? 16.f * scale : 0.f;
    const float x = pad + (icon > 0 ? icon + 8.f * scale : 0.f);
    return {pad, icon, x, std::max(0.f, width - x - pad)};
}
struct SplitLayout {
    bool horizontal;
    float main, detail;
};
inline SplitLayout split_layout(float width, float height, float gapX, float gapY, float scale) {
    scale = std::max(.1f, scale);
    const bool horizontal = width >= 620.f * scale;
    const float available = std::max(2.f, horizontal ? width - gapX : height - gapY);
    const float detail = horizontal ? std::clamp(width * .36f, 244.f * scale, 370.f * scale) : available * .46f;
    const float bounded = std::clamp(detail, 1.f, available - 1.f);
    return {horizontal, available - bounded, bounded};
}
struct WorkspaceLayout {
    float sidebar, body, footer;
};
// Reserve the measured footer row and the sidebar column, then hand the rest of
// the height to the page. footerHeight is row_height() over the same slots the
// workspace later draws, so a wrapped command row cannot overlap the page.
inline WorkspaceLayout workspace_layout(float availableWidth, float availableHeight, float footerHeight, float gapY, float scale) {
    availableHeight = std::max(1.f, availableHeight);
    footerHeight = std::max(0.f, footerHeight);
    gapY = std::max(0.f, gapY);
    const float footer = footerHeight + gapY * 2 + 1;
    return {sidebar_width(availableWidth, scale), std::max(1.f, availableHeight - footer), footer};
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

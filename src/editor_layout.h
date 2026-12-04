#pragma once
// Editor-only geometry. All inputs are physical ImGui pixels, scale is font/16.
#include <algorithm>
namespace swlayout {
struct Layout {
    bool sidebar;
    float navWidth, bodyHeight, footerHeight;
};
inline Layout workspace(float width, float height, float scale, float frame, float line, float gap) {
    scale = std::max(.1f, scale);
    height = std::max(0.f, height);
    const float footer = frame + line + gap * 3 + 1;
    const float remaining = std::max(1.f, height - footer);
    const bool sidebar = width >= 620 * scale && remaining >= 180 * scale;
    // Reserve the navigation selector and its spacing only in the narrow layout.
    return {sidebar, 128 * scale, std::max(1.f, remaining - (sidebar ? 0.f : frame + gap)), footer};
}
inline float chart_height(float font) { return std::max(64.f, 6.5f * font); }
}

#pragma once
// Small original line icons drawn with the window draw list. No icon font,
// texture atlas or platform glyphs. The layer names glyphs; the host decides
// which page asks for which one.
#include "imgui.h"
#include <algorithm>
namespace swui {
namespace icon {
using Glyph = void (*)(ImVec2 pos, float size, ImU32 color);
// Shared drawing primitives. Two levels of indirection, no internal ImGui API.
inline void monitor(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    dl->AddRect(p(.08f, .12f), p(.92f, .72f), color, size * .08f, 0, stroke);
    dl->AddLine(p(.5f, .72f), p(.5f, .88f), color, stroke);
    dl->AddLine(p(.29f, .88f), p(.71f, .88f), color, stroke);
}
inline void gallery(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    dl->AddRect(p(.08f, .12f), p(.92f, .88f), color, size * .08f, 0, stroke);
    dl->AddCircleFilled(p(.68f, .32f), .075f * size, color, 12);
    dl->AddLine(p(.13f, .75f), p(.39f, .45f), color, stroke);
    dl->AddLine(p(.39f, .45f), p(.57f, .65f), color, stroke);
    dl->AddLine(p(.57f, .65f), p(.72f, .52f), color, stroke);
    dl->AddLine(p(.72f, .52f), p(.88f, .72f), color, stroke);
}
inline void clock(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    dl->AddCircle(p(.5f, .5f), size * .39f, color, 20, stroke);
    dl->AddLine(p(.5f, .27f), p(.5f, .51f), color, stroke);
    dl->AddLine(p(.5f, .51f), p(.67f, .62f), color, stroke);
}
inline void sliders(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    dl->AddCircle(p(.5f, .5f), size * .39f, color, 20, stroke);
    dl->AddLine(p(.5f, .12f), p(.5f, .88f), color, stroke);
    for (float y : {.35f, .5f, .65f}) dl->AddLine(p(.54f, y), p(.78f, y), color, stroke);
}
inline void pulse(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    dl->AddLine(p(.08f, .54f), p(.26f, .54f), color, stroke);
    dl->AddLine(p(.26f, .54f), p(.40f, .23f), color, stroke);
    dl->AddLine(p(.40f, .23f), p(.58f, .78f), color, stroke);
    dl->AddLine(p(.58f, .78f), p(.73f, .43f), color, stroke);
    dl->AddLine(p(.73f, .43f), p(.92f, .43f), color, stroke);
}
inline void list(ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    for (float y : {.24f, .50f, .76f}) dl->AddLine(p(.12f, y), p(.88f, y), color, stroke);
    dl->AddCircleFilled(p(.33f, .24f), .10f * size, color, 12);
    dl->AddCircleFilled(p(.67f, .50f), .10f * size, color, 12);
    dl->AddCircleFilled(p(.44f, .76f), .10f * size, color, 12);
}
}
}

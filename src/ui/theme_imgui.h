#pragma once
// Portable ImGui style application. The caller resolves its own preference
// document into a Style, so this header depends on no settings format.
#include "theme_palette.h"
#include "ui_layout.h"
#include "imgui.h"
namespace swtheme {
// Set by the host once the system Semibold face is loaded.
inline ImFont* semiboldFont = nullptr;
inline ImVec4 color(RGB c) { return ImVec4(float(component(c, 16)) / 255.f, float(component(c, 8)) / 255.f, float(component(c, 0)) / 255.f, 1); }
struct Style {
    Palette palette;
    bool compact = false;
    double scale = 1.;
    float dpi = 1.f;
};
inline void apply(const Style& style, float dpi) {
    const auto& p = style.palette;
    auto& st = ImGui::GetStyle();
    st = ImGuiStyle();
    if (luminance(p.background) > .5)
        ImGui::StyleColorsLight();
    else
        ImGui::StyleColorsDark();
    const auto m = swui::metrics(style.compact);
    st.WindowRounding = 0;
    st.WindowBorderSize = 0;
    st.ChildRounding = m.radius;
    st.ChildBorderSize = 0;
    st.FrameRounding = m.radius;
    st.FrameBorderSize = 1;
    st.PopupRounding = m.radius;
    st.PopupBorderSize = 1;
    st.GrabRounding = m.radius;
    st.TabRounding = m.radius;
    st.TabBarBorderSize = 1;
    st.TabBarOverlineSize = 2;
    st.ScrollbarRounding = m.radius;
    st.WindowPadding = ImVec2(m.margin, m.margin);
    st.FramePadding = ImVec2(m.padX, m.padY);
    st.ItemSpacing = ImVec2(m.gap, m.rowGap);
    st.ItemInnerSpacing = ImVec2(m.gap, m.rowGap);
    st.CellPadding = ImVec2(0, m.rowGap * .5f);
    st.ScrollbarSize = 9;
    st.GrabMinSize = 8;
    st.SeparatorTextBorderSize = 0;
    st.SeparatorTextPadding = ImVec2(0, m.rowGap);
    auto& c = st.Colors;
    // Ordinary hover and press are neutral; accent belongs to selection,
    // focus, checkmarks and the primary action.
    const auto hover = readable_tint(p.control, p.text, p.text, .09);
    const auto active = readable_tint(p.control, p.text, p.text, .16);
    const auto selected = readable_tint(p.surface, p.accent, p.text, .24);
    c[ImGuiCol_Text] = color(p.text);
    c[ImGuiCol_TextDisabled] = color(blend(p.muted, p.text, .28));
    c[ImGuiCol_WindowBg] = color(p.background);
    c[ImGuiCol_ChildBg] = color(p.background);
    c[ImGuiCol_PopupBg] = color(p.surface);
    c[ImGuiCol_Border] = color(p.border);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = color(p.control);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered] = color(hover);
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive] = color(active);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = color(p.background);
    c[ImGuiCol_TitleBgActive] = c[ImGuiCol_MenuBarBg] = color(p.surface);
    c[ImGuiCol_Header] = color(selected);
    c[ImGuiCol_HeaderHovered] = color(readable_tint(p.surface, p.text, p.text, .10));
    c[ImGuiCol_HeaderActive] = color(readable_tint(p.surface, p.accent, p.text, .30));
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = color(p.accent);
    c[ImGuiCol_Separator] = color(p.border);
    c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_SeparatorActive] = color(p.accent);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = color(p.border);
    c[ImGuiCol_ScrollbarGrabHovered] = color(hover);
    c[ImGuiCol_ScrollbarGrabActive] = color(active);
    c[ImGuiCol_ResizeGrip] = color(p.border);
    c[ImGuiCol_ResizeGripHovered] = c[ImGuiCol_ResizeGripActive] = color(p.accent);
    c[ImGuiCol_TextSelectedBg] = color(selected);
    c[ImGuiCol_TextLink] = color(p.accent);
    c[ImGuiCol_DragDropTarget] = color(p.accent);
    c[ImGuiCol_UnsavedMarker] = color(p.warning);
    c[ImGuiCol_NavCursor] = color(p.accent);
    c[ImGuiCol_PlotLines] = c[ImGuiCol_PlotHistogram] = color(p.accent);
    c[ImGuiCol_PlotLinesHovered] = c[ImGuiCol_PlotHistogramHovered] = color(p.warning);
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = color(p.control);
    c[ImGuiCol_TabSelected] = c[ImGuiCol_TabDimmedSelected] = color(selected);
    c[ImGuiCol_TabHovered] = color(hover);
    c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_TabDimmedSelectedOverline] = color(p.accent);
    c[ImGuiCol_TableHeaderBg] = color(p.control);
    c[ImGuiCol_TableBorderStrong] = c[ImGuiCol_TableBorderLight] = color(p.border);
    c[ImGuiCol_TableRowBgAlt] = color(blend(p.surface, p.control, .4));
    st.ScaleAllSizes(dpi * static_cast<float>(style.scale));
    // ScaleAllSizes rounds sizes down; retain a visible hairline at 85%.
    st.FrameBorderSize = std::max(1.f, st.FrameBorderSize);
    st.PopupBorderSize = std::max(1.f, st.PopupBorderSize);
    st.FontSizeBase = m.font;
    st.FontScaleDpi = dpi;
    st.FontScaleMain = static_cast<float>(style.scale);
}
// Use ImGui's normal button item for keyboard focus, ID, activation and disabled state.
// Standard navigable ImGui item with a custom-painted switch; no internal API or animation timer.
inline bool toggle(const char* label, bool* value, const Palette& p) {
    const auto& style = ImGui::GetStyle();
    float h = ImGui::GetFrameHeight(), trackH = h * .68f, trackW = trackH * 1.8f, gap = style.ItemInnerSpacing.x;
    float wrap = std::max(1.f, ImGui::GetContentRegionAvail().x - trackW - gap);
    auto text = ImGui::CalcTextSize(label, nullptr, false, wrap);
    auto origin = ImGui::GetCursorScreenPos();
    float height = std::max(h, text.y + style.FramePadding.y * 2);
    bool pressed = ImGui::InvisibleButton(label, ImVec2(trackW + gap + text.x, height), ImGuiButtonFlags_EnableNav);
    if (pressed) *value = !*value;
    if (!ImGui::IsItemVisible()) return pressed;
    auto* dl = ImGui::GetWindowDrawList();
    float y = origin.y + (h - trackH) * .5f, r = trackH * .5f;
    RGB fill = *value ? p.accent : (ImGui::IsItemHovered() ? blend(p.control, p.accent, .2) : p.control);
    auto a = ImVec2(origin.x, y), b = ImVec2(origin.x + trackW, y + trackH);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(color(fill)), r);
    if (!*value) dl->AddRect(a, b, ImGui::GetColorU32(color(p.border)), r);
    dl->AddCircleFilled(ImVec2(*value ? b.x - r : a.x + r, y + r), r * .76f, ImGui::GetColorU32(color(*value ? ink(fill) : p.text)));
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(b.x + gap, origin.y + style.FramePadding.y), ImGui::GetColorU32(ImGuiCol_Text), label, nullptr, wrap);
    return pressed;
}
// Thin track, filled portion, circular thumb and a right aligned value. The
// underlying SliderFloat still owns keyboard navigation and ctrl-click entry,
// so the widget keeps focus, arrows and direct numerical input.
inline bool labeled_slider(const char* label, float* value, float low, float high, const char* format) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, format, *value);
    const float textWidth = ImGui::CalcTextSize(buffer).x;
    const float rightEdge = ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetCursorPosX() + textWidth < rightEdge) ImGui::SameLine(rightEdge - textWidth);
    ImGui::TextUnformatted(buffer);
    const ImVec4 trackColor = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
    const ImVec4 fillColor = ImGui::GetStyleColorVec4(ImGuiCol_SliderGrab);
    const ImVec4 textColor = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0, 0, 0, 0));
    const bool changed = ImGui::SliderFloat("##value", value, low, high, "");
    ImGui::PopStyleColor(5);
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    const bool active = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
    const float fraction = (high > low) ? std::clamp((*value - low) / (high - low), 0.f, 1.f) : 0.f;
    auto* dl = ImGui::GetWindowDrawList();
    const float cy = mn.y + (mx.y - mn.y) * 0.5f, x0 = mn.x + 10.f, x1 = mx.x - 10.f;
    const ImU32 track = ImGui::GetColorU32(ImVec4(trackColor.x, trackColor.y, trackColor.z, 1.f));
    const ImU32 fill = ImGui::GetColorU32(fillColor);
    dl->AddLine(ImVec2(x0, cy), ImVec2(x1, cy), track, 4.f);
    dl->AddLine(ImVec2(x0, cy), ImVec2(x0 + (x1 - x0) * fraction, cy), fill, 4.f);
    const ImVec2 thumb(x0 + (x1 - x0) * fraction, cy);
    dl->AddCircleFilled(thumb, hovered || active ? 8.f : 7.f, fill);
    dl->AddCircle(thumb, hovered || active ? 8.f : 7.f, ImGui::GetColorU32(ImVec4(trackColor.x, trackColor.y, trackColor.z, .9f)), 0, 1.4f);
    (void)textColor;
    ImGui::PopID();
    return changed;
}

// Small chevron over the stock combo arrow.
inline void combo_chevron() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    const ImU32 back = ImGui::GetColorU32(ImGuiCol_FrameBg);
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    const float cy = mn.y + (mx.y - mn.y) * 0.5f;
    dl->AddRectFilled(ImVec2(mx.x - 32.f, mn.y + 1.f), ImVec2(mx.x - 2.f, mx.y - 1.f), back, 4.f);
    dl->AddLine(ImVec2(mx.x - 21.f, cy - 2.f), ImVec2(mx.x - 17.f, cy + 2.f), ink, 1.4f);
    dl->AddLine(ImVec2(mx.x - 17.f, cy + 2.f), ImVec2(mx.x - 13.f, cy - 2.f), ink, 1.4f);
}

inline bool primary(const char* label, const Palette& p) {
    ImGui::PushStyleColor(ImGuiCol_Button, color(p.accent));
    auto text = ink(p.accent);
    auto toward = text == 0 ? 0xffffffu : 0u;
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color(blend(p.accent, toward, .10)));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, color(blend(p.accent, toward, .20)));
    ImGui::PushStyleColor(ImGuiCol_Text, color(ink(p.accent)));
    bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(4);
    return pressed;
}
}

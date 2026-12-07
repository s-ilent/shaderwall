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
    // Publish the density before anything measures itself this frame.
    swui::compact_density() = style.compact;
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
    // Focus must be visible without relying on colour alone: the cursor is drawn
    // with a minimum thickness so it survives low-contrast accents and dense
    // layouts, and the accent is chosen for contrast by swtheme::palette().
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
    // Keep the focus cursor visible whenever keyboard navigation is in use, so a
    // user who tabs into a page can see where they are without pressing an arrow
    // key first. Mouse use still hides it.
    ImGui::GetIO().ConfigNavCursorVisibleAlways = true;
    // ScaleAllSizes rounds sizes down; retain a visible hairline at 85%.
    st.FrameBorderSize = std::max(1.f, st.FrameBorderSize);
    st.PopupBorderSize = std::max(1.f, st.PopupBorderSize);
    st.FontSizeBase = m.font;
    st.FontScaleDpi = dpi;
    st.FontScaleMain = static_cast<float>(style.scale);
}
}

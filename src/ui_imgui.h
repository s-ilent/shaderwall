#pragma once
// Reusable layout adapter. Forms and command rows accept ordinary C++ callbacks;
// the application supplies data/actions, not cursor arithmetic. Public ImGui API.
#include "theme_imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <functional>
#include <initializer_list>
#include <utility>
namespace swui {
inline float scale() {
    const auto& st = ImGui::GetStyle();
    return st.FontScaleMain * st.FontScaleDpi;
}
inline float dp(float value) { return value * scale(); }
inline float button_width(const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x; }
struct Slot {
    Item size;
    std::function<void(float)> draw;
};
inline void row(const std::vector<Slot>& items) {
    std::vector<Item> sizes;
    for (const auto& i : items) sizes.push_back(i.size);
    const auto gap = ImGui::GetStyle().ItemSpacing.x;
    auto placements = flow(ImGui::GetContentRegionAvail().x, gap, sizes);
    size_t i = 0;
    for (const auto& item : items) {
        auto p = placements[i];
        if (i && p.line == placements[i - 1].line) ImGui::SameLine(0, gap);
        ImGui::BeginGroup();
        item.draw(p.width);
        ImGui::EndGroup();
        ++i;
    }
}
inline void help_tip(const char* help) {
    if (help && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", help);
}
inline Slot button(const char* label, std::function<void()> fn, bool enabled = true, const swtheme::Palette* primary = nullptr, const char* help = nullptr) {
    const auto w = button_width(label);
    return {{w, w, 0}, [=](float width) {ImGui::BeginDisabled(!enabled);if(primary){ImGui::PushStyleColor(ImGuiCol_Button,swtheme::color(primary->accent));ImGui::PushStyleColor(ImGuiCol_Text,swtheme::color(swtheme::ink(primary->accent)));ImGui::PushStyleColor(ImGuiCol_ButtonHovered,swtheme::color(swtheme::blend(primary->accent,swtheme::ink(primary->accent),.1)));ImGui::PushStyleColor(ImGuiCol_ButtonActive,swtheme::color(swtheme::blend(primary->accent,swtheme::ink(primary->accent),.2)));}const bool pressed=ImGui::Button(label,ImVec2(width,0));help_tip(help);if(pressed)fn();if(primary)ImGui::PopStyleColor(4);ImGui::EndDisabled(); }};
}
inline Slot flexible(std::function<void(float)> fn, float minimum = 90, float preferred = 160) { return {{dp(minimum), dp(preferred), 1}, std::move(fn)}; }
inline Slot fixed(std::function<void(float)> fn, float width) { return {{dp(width), dp(width), 0}, std::move(fn)}; }
inline void caption(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}
// Draw literal text inside a measured single-line slot. Keep the original UTF-8
// string intact; clipping must not split a codepoint or reinterpret ## as an ID.
inline bool clipped_text(ImVec2 pos, float width, ImU32 color, const char* text) {
    const float height = ImGui::GetTextLineHeight();
    const float extent = ImGui::CalcTextSize(text, nullptr, false).x;
    if (width <= 0) return extent > 0;
    auto* dl = ImGui::GetWindowDrawList();
    const bool clipped = extent > width;
    const float dots = ImGui::CalcTextSize("...").x;
    const bool ellipsis = clipped && width > dots * 2;
    const float end = pos.x + width;
    dl->PushClipRect(pos, ImVec2(end - (ellipsis ? dots : 0), pos.y + height), true);
    dl->AddText(pos, color, text);
    dl->PopClipRect();
    if (ellipsis) {
        dl->PushClipRect(ImVec2(end - dots, pos.y), ImVec2(end, pos.y + height), true);
        dl->AddText(ImVec2(end - dots, pos.y), color, "...");
        dl->PopClipRect();
    }
    return clipped;
}
inline void section(const char* title) {
    ImGui::Spacing();
    ImGui::PushFont(swtheme::semiboldFont, metrics(false).font);
    const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
    const float height = ImGui::GetFrameHeight();
    ImGui::Dummy(ImVec2(width, height));
    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
    const float pad = dp(6);
    clipped_text(ImVec2(a.x + pad, a.y + ImGui::GetStyle().FramePadding.y), std::max(0.f, width - 2 * pad), ImGui::GetColorU32(ImGuiCol_Text), title);
    ImGui::PopFont();
}
// An unframed disclosure keeps the accent for selection, not section chrome.
inline bool disclosure(const char* label) {
    return ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding);
}
// Non-owning callbacks only live for the current frame. Forms share a label
// column, with long labels wrapping and narrow panels stacking.
struct Field {
    const char* label;
    std::function<void(float)> draw;
    const char* help = nullptr;
};
inline void form(const char* id, std::initializer_list<Field> fields, float labelWidth = 0) {
    auto m = metrics(false);
    m.gap = ImGui::GetStyle().ItemSpacing.x / scale();
    const float label = dp(labelWidth > 0 ? labelWidth : 148.f);
    // Property fields should use the available value column, not stop at 320 dp.
    m.fieldMax = std::max(m.fieldMax, ImGui::GetContentRegionAvail().x / scale());
    auto l = form_layout(ImGui::GetContentRegionAvail().x, label, scale(), m);
    ImGui::PushID(id);
    if (l.stacked) {
        for (const auto& f : fields) {
            ImGui::PushID(f.label);
            ImGui::TextWrapped("%s", f.label);
            help_tip(f.help);
            f.draw(l.field);
            help_tip(f.help);
            ImGui::PopID();
        }
    } else if (ImGui::BeginTable("##form", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, l.label + dp(m.gap));
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        for (const auto& f : fields) {
            ImGui::PushID(f.label);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + l.label);
            ImGui::TextUnformatted(f.label);
            ImGui::PopTextWrapPos();
            help_tip(f.help);
            ImGui::TableSetColumnIndex(1);
            f.draw(std::max(1.f, std::min(l.field, ImGui::GetContentRegionAvail().x)));
            help_tip(f.help);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}
inline Field toggle(const char* label, bool& value, const char* help = nullptr) {
    return {label, [&value](float) { ImGui::Checkbox("##value", &value); }, help};
}
inline Field text(const char* label, std::string& value, const char* hint = "", const char* help = nullptr) {
    return {label, [&value, hint](float w) {ImGui::SetNextItemWidth(w);ImGui::InputTextWithHint("##value",hint,&value); }, help};
}
// A single value, two native controls. Keep a fixed-width editable number at
// the right and let the slider occupy the remaining width; narrow rows use
// only the numeric field. Grouping also gives context menus the whole field.
template <class T>
inline bool numeric_pair(float width, ImGuiDataType type, T& value, T low, T high, const char* format) {
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const auto layout = numeric_layout(width, gap, scale());
    T next = value;
    bool changed = false;
    ImGui::BeginGroup();
    if (layout.slider > 0 && low < high) {
        ImGui::SetNextItemWidth(layout.slider);
        const auto track = ImGui::GetColorU32(ImGuiCol_FrameBg), fill = ImGui::GetColorU32(ImGuiCol_SliderGrab);
        const auto thumb = ImGui::GetColorU32(ImGuiCol_Text);
        for (auto col : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive})
            ImGui::PushStyleColor(col, ImVec4(0, 0, 0, 0));
        changed = ImGui::SliderScalar("##range", type, &next, &low, &high, "",
            ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_NoInput);
        ImGui::PopStyleColor(5);
        if (ImGui::IsItemVisible()) {
            const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            const float inset = ImGui::GetStyle().GrabMinSize * .5f + 2.f;
            const float x0 = a.x + inset, x1 = std::max(x0, b.x - inset), y = (a.y + b.y) * .5f;
            const float fraction = static_cast<float>(std::clamp((double(next) - double(low)) / (double(high) - double(low)), 0., 1.));
            const float x = x0 + (x1 - x0) * fraction;
            auto* dl = ImGui::GetWindowDrawList();
            dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), track, dp(4));
            dl->AddLine(ImVec2(x0, y), ImVec2(x, y), fill, dp(4));
            dl->AddRectFilled(ImVec2(x - dp(4), y - dp(6)), ImVec2(x + dp(4), y + dp(6)), thumb, dp(2));
        }
        ImGui::SameLine(0, gap);
    }
    ImGui::SetNextItemWidth(low < high && layout.slider > 0 ? layout.number : std::max(1.f, width));
    changed = ImGui::InputScalar("##number", type, &next, nullptr, nullptr, format) || changed;
    ImGui::EndGroup();
    if (!changed || !std::isfinite(next)) return false;
    next = std::clamp(next, low, high);
    if (next == value) return false;
    value = next;
    return true;
}
inline Field range(const char* label, double& value, double low, double high, double factor = 1, const char* format = "%.0f", const char* help = nullptr) {
    return {label, [&value, low, high, factor, format](float w) {
                double v = value * factor;
                if (numeric_pair(w, ImGuiDataType_Double, v, low * factor, high * factor, format))
                    value = std::clamp(v / factor, low, high);
            },
        help};
}
// Master/detail panel geometry is chosen once from the available space.
// Both panes own their scroll area; the outer page does not nest a gallery
// inside an arbitrary fixed-height scroller. Narrow screens use a vertical split.
template <class Main, class Detail>
inline void split(const char* id, Main&& main, Detail&& detail) {
    ImGui::PushID(id);
    const auto a = ImGui::GetContentRegionAvail();
    const auto gap = ImGui::GetStyle().ItemSpacing;
    const auto l = split_layout(a.x, a.y, gap.x, gap.y, scale());
    if (l.horizontal) {
        if (ImGui::BeginChild("##main", ImVec2(l.main, std::max(1.f, a.y)), ImGuiChildFlags_None)) main();
        ImGui::EndChild();
        ImGui::SameLine(0, gap.x);
        if (ImGui::BeginChild("##detail", ImVec2(0, std::max(1.f, a.y)), ImGuiChildFlags_None)) detail();
        ImGui::EndChild();
    } else {
        if (ImGui::BeginChild("##main", ImVec2(0, l.main), ImGuiChildFlags_None)) main();
        ImGui::EndChild();
        if (ImGui::BeginChild("##detail", ImVec2(0, l.detail), ImGuiChildFlags_None)) detail();
        ImGui::EndChild();
    }
    ImGui::PopID();
}
// The root owns navigation, page scrolling and the measured footer.
enum class NavigationGroup { Main,
    Displays,
    Utilities,
    Settings };
struct Tab {
    std::string id, title;
    NavigationGroup group = NavigationGroup::Main;
    std::string subtitle;
};
// Small original line icons. No icon font, texture atlas or platform glyphs.
inline void navigation_icon(const Tab& tab, ImVec2 pos, float size, ImU32 color) {
    auto* dl = ImGui::GetWindowDrawList();
    const float stroke = std::max(1.f, size / 12.f);
    auto p = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
    auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(p(x0, y0), p(x1, y1), color, stroke); };
    auto rect = [&](float x0, float y0, float x1, float y1) { dl->AddRect(p(x0, y0), p(x1, y1), color, size * .08f, 0, stroke); };
    auto dot = [&](float x, float y, float radius) { dl->AddCircleFilled(p(x, y), radius * size, color, 12); };
    if (tab.group == NavigationGroup::Displays) {
        rect(.08f, .12f, .92f, .72f);
        line(.5f, .72f, .5f, .88f);
        line(.29f, .88f, .71f, .88f);
    } else if (tab.id == "library") {
        rect(.08f, .12f, .92f, .88f);
        dot(.68f, .32f, .075f);
        line(.13f, .75f, .39f, .45f);
        line(.39f, .45f, .57f, .65f);
        line(.57f, .65f, .72f, .52f);
        line(.72f, .52f, .88f, .72f);
    } else if (tab.id == "screensaver") {
        dl->AddCircle(p(.5f, .5f), size * .39f, color, 20, stroke);
        line(.5f, .27f, .5f, .51f);
        line(.5f, .51f, .67f, .62f);
    } else if (tab.id == "appearance") {
        dl->AddCircle(p(.5f, .5f), size * .39f, color, 20, stroke);
        line(.5f, .12f, .5f, .88f);
        for (float y : {.35f, .5f, .65f}) line(.54f, y, .78f, y);
    } else if (tab.id == "diagnostics") {
        line(.08f, .54f, .26f, .54f);
        line(.26f, .54f, .40f, .23f);
        line(.40f, .23f, .58f, .78f);
        line(.58f, .78f, .73f, .43f);
        line(.73f, .43f, .92f, .43f);
    } else {
        for (float y : {.24f, .50f, .76f}) line(.12f, y, .88f, y);
        dot(.33f, .24f, .10f);
        dot(.67f, .50f, .10f);
        dot(.44f, .76f, .10f);
    }
}
inline bool navigation_item(const Tab& tab, bool selected) {
    ImGui::PushID(static_cast<int>(tab.group));
    ImGui::PushID(tab.id.c_str());
    const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
    const float height = std::max(ImGui::GetFrameHeight(), dp(26));
    const auto pos = ImGui::GetCursorScreenPos();
    const auto l = navigation_row(width, scale());
    // Native Selectable owns focus, keyboard activation, hover and clipping.
    const bool pressed = ImGui::Selectable("##entry", selected, ImGuiSelectableFlags_None, ImVec2(width, height));
    if (ImGui::IsItemVisible()) {
        auto* dl = ImGui::GetWindowDrawList();
        const auto accent = ImGui::GetColorU32(ImGuiCol_CheckMark);
        const auto text = ImGui::GetColorU32(ImGuiCol_Text);
        if (selected) dl->AddRectFilled(ImVec2(pos.x, pos.y + dp(3)), ImVec2(pos.x + std::min(dp(2), width), pos.y + height - dp(3)), accent, dp(1));
        if (l.icon > 0) navigation_icon(tab, ImVec2(pos.x + l.padding, pos.y + (height - l.icon) * .5f), l.icon, text);
        const bool clipped = clipped_text(ImVec2(pos.x + l.textX, pos.y + (height - ImGui::GetTextLineHeight()) * .5f), l.textWidth, text, tab.title.c_str());
        if (clipped && (ImGui::IsItemHovered() || ImGui::IsItemFocused())) ImGui::SetTooltip("%s", tab.title.c_str());
    }
    ImGui::PopID();
    ImGui::PopID();
    return pressed;
}
inline Slot status_slot(const std::string& text, swtheme::RGB color) {
    return flexible([text, color](float w) {
        auto origin = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight();
        ImGui::Dummy(ImVec2(w, h));
        const bool clipped = clipped_text(ImVec2(origin.x, origin.y + (h - ImGui::GetTextLineHeight()) * .5f), w, ImGui::GetColorU32(swtheme::color(color)), text.c_str());
        if (clipped && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text.c_str());
    },
        80, 140);
}
inline float row_height(const std::vector<Slot>& items) {
    std::vector<Item> sizes;
    for (const auto& i : items) sizes.push_back(i.size);
    auto p = flow(ImGui::GetContentRegionAvail().x, ImGui::GetStyle().ItemSpacing.x, sizes);
    return p.empty() ? 0.f : float(p.back().line + 1) * ImGui::GetFrameHeightWithSpacing() - ImGui::GetStyle().ItemSpacing.y;
}
template <class Draw>
inline void workspace(const std::vector<Tab>& labels, int& selection, int& lastDrawn, ImTextureID mark, const char* version, Draw&& draw, const std::vector<Slot>& footer) {
    if (mark != ImTextureID_Invalid) {
        ImGui::Image(mark, ImVec2(dp(20), dp(20)));
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(swtheme::semiboldFont, metrics(false).heading);
    ImGui::TextUnformatted("ShaderWall");
    ImGui::PopFont();
    const float versionX = ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(version).x;
    const float titleEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    if (versionX >= titleEnd + ImGui::GetStyle().ItemSpacing.x) {
        ImGui::SameLine(versionX);
        ImGui::TextDisabled("%s", version);
    }
    ImGui::Separator();
    const int current = selection;
    int requested = current;
    const auto avail = ImGui::GetContentRegionAvail();
    const float reserve = row_height(footer) + ImGui::GetStyle().ItemSpacing.y * 2 + 1;
    const float height = std::max(1.f, avail.y - reserve);
    const float width = sidebar_width(avail.x, scale());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(dp(7), dp(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, dp(2)));
    if (ImGui::BeginChild("##navigation", ImVec2(width, height), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        for (auto group : {NavigationGroup::Main, NavigationGroup::Displays, NavigationGroup::Utilities, NavigationGroup::Settings}) {
            bool heading = false;
            for (size_t i = 0; i < labels.size(); ++i) {
                const auto& item = labels[i];
                if (item.group != group) continue;
                if (!heading && group != NavigationGroup::Main) {
                    ImGui::Spacing();
                    ImGui::Separator();
                    if (group != NavigationGroup::Utilities) ImGui::TextDisabled("%s", group == NavigationGroup::Displays ? "Displays" : "Developer");
                    heading = true;
                }
                if (navigation_item(item, current == static_cast<int>(i))) requested = static_cast<int>(i);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (current >= 0 && static_cast<size_t>(current) < labels.size()) {
        const auto& page = labels[static_cast<size_t>(current)];
        ImGui::PushID(page.id.c_str());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(dp(8), dp(4)));
        if (ImGui::BeginChild("##page", ImVec2(0, height), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::PushFont(swtheme::semiboldFont, metrics(false).heading * 1.22f);
            ImGui::TextWrapped("%s", page.title.c_str());
            ImGui::PopFont();
            if (!page.subtitle.empty()) caption(page.subtitle.c_str());
            ImGui::Spacing();
            if (ImGui::BeginChild("##page-content", ImVec2(0, 0), ImGuiChildFlags_None)) draw(current);
            ImGui::EndChild();
            lastDrawn = current;
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopID();
    }
    ImGui::Separator();
    row(footer);
    // The footer was constructed for the current page. Navigation takes effect
    // next frame, so its commands never acquire the newly selected page's scope.
    if (selection == current) selection = requested;
}
}

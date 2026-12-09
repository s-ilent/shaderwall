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
    ImGui::PushFont(swtheme::semiboldFont, metrics().font);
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
// A control's visible text and its identity. The identity is a semantic id the
// host chooses, never the displayed text, so a translation cannot rename a widget,
// move the ImGui id stack or drop edit state mid-keystroke. A plain string still
// stands for itself, so a host with no localisation needs no change.
struct Label {
    const char* text;
    const char* id;
    Label(const char* value) noexcept : text(value), id(value) {}
    Label(const char* shown, const char* identity) noexcept : text(shown), id(identity) {}
};
struct Field {
    Label label;
    std::function<void(float)> draw;
    const char* help = nullptr;
};
inline void form(const char* id, std::initializer_list<Field> fields, float labelWidth = 0) {
    auto m = metrics();
    m.gap = ImGui::GetStyle().ItemSpacing.x / scale();
    const float label = dp(labelWidth > 0 ? labelWidth : 148.f);
    // Property fields should use the available value column, not stop at 320 dp.
    m.fieldMax = std::max(m.fieldMax, ImGui::GetContentRegionAvail().x / scale());
    auto l = form_layout(ImGui::GetContentRegionAvail().x, label, scale(), m);
    ImGui::PushID(id);
    if (l.stacked) {
        for (const auto& f : fields) {
            ImGui::PushID(f.label.id);
            ImGui::TextWrapped("%s", f.label.text);
            help_tip(f.help);
            f.draw(l.field);
            help_tip(f.help);
            ImGui::PopID();
        }
    } else if (ImGui::BeginTable("##form", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, l.label + dp(m.gap));
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        for (const auto& f : fields) {
            ImGui::PushID(f.label.id);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + l.label);
            ImGui::TextUnformatted(f.label.text);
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
inline Field toggle(Label label, bool& value, const char* help = nullptr) {
    return {label, [&value](float) { ImGui::Checkbox("##value", &value); }, help};
}
inline Field text(Label label, std::string& value, const char* hint = "", const char* help = nullptr) {
    return {label, [&value, hint](float w) {ImGui::SetNextItemWidth(w);ImGui::InputTextWithHint("##value",hint,&value); }, help};
}
// A path value with an adjacent Browse button. The button moves below the field
// when the column is too narrow to hold both, so the field never collapses to an
// unusable width.
inline Field path_field(Label label, std::string& value, const char* hint, std::function<void()> browse, const char* browseLabel, const char* help = nullptr) {
    return {label, [&value, hint, help, browseLabel, browse = std::move(browse)](float w) {
                const float gap = ImGui::GetStyle().ItemSpacing.x, browseWidth = button_width(browseLabel);
                const bool beside = w > browseWidth + gap + dp(64);
                ImGui::SetNextItemWidth(beside ? w - browseWidth - gap : w);
                ImGui::InputTextWithHint("##value", hint, &value);
                help_tip(help);
                if (beside) ImGui::SameLine();
                if (ImGui::Button(browseLabel)) browse();
            },
        help};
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
inline Field range(Label label, double& value, double low, double high, double factor = 1, const char* format = "%.0f", const char* help = nullptr) {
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
}

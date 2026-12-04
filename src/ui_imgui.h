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
inline void row(std::initializer_list<Slot> items) {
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
inline Slot button(const char* label, std::function<void()> fn, bool enabled = true, const swtheme::Palette* primary = nullptr) {
    const auto w = button_width(label);
    return {{w, w, 0}, [=](float width) {ImGui::BeginDisabled(!enabled);if(primary){ImGui::PushStyleColor(ImGuiCol_Button,swtheme::color(primary->accent));ImGui::PushStyleColor(ImGuiCol_Text,swtheme::color(swtheme::ink(primary->accent)));ImGui::PushStyleColor(ImGuiCol_ButtonHovered,swtheme::color(swtheme::blend(primary->accent,swtheme::ink(primary->accent),.1)));ImGui::PushStyleColor(ImGuiCol_ButtonActive,swtheme::color(swtheme::blend(primary->accent,swtheme::ink(primary->accent),.2)));}if(ImGui::Button(label,ImVec2(width,0)))fn();if(primary)ImGui::PopStyleColor(4);ImGui::EndDisabled(); }};
}
inline Slot flexible(std::function<void(float)> fn, float minimum = 90, float preferred = 160) { return {{dp(minimum), dp(preferred), 1}, std::move(fn)}; }
inline Slot fixed(std::function<void(float)> fn, float width) { return {{dp(width), dp(width), 0}, std::move(fn)}; }
inline void caption(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}
inline void section(const char* title) {
    ImGui::Dummy(ImVec2(0, dp(4)));
    ImGui::PushFont(swtheme::semiboldFont, 16);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}
// Non-owning callbacks only live for the current frame. Label text is measured
// before rendering, and long labels wrap at the same column boundary.
struct Field {
    const char* label;
    std::function<void(float)> draw;
    const char* help = nullptr;
};
inline void form(const char* id, std::initializer_list<Field> fields, float labelWidth = 0) {
    float widest = 0;
    for (const auto& f : fields) widest = std::max(widest, ImGui::CalcTextSize(f.label).x);
    auto l = form_layout(ImGui::GetContentRegionAvail().x, labelWidth > 0 ? dp(labelWidth) : widest, scale(), metrics(false));
    ImGui::PushID(id);
    if (l.stacked) {
        for (const auto& f : fields) {
            ImGui::PushID(f.label);
            ImGui::TextWrapped("%s", f.label);
            f.draw(l.field);
            if (f.help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.help);
            ImGui::PopID();
        }
    } else if (ImGui::BeginTable("##form", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, l.label + dp(metrics(false).gap));
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        for (const auto& f : fields) {
            ImGui::PushID(f.label);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + l.label);
            ImGui::TextUnformatted(f.label);
            ImGui::PopTextWrapPos();
            if (f.help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.help);
            ImGui::TableSetColumnIndex(1);
            f.draw(std::max(1.f, std::min(l.field, ImGui::GetContentRegionAvail().x)));
            if (f.help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.help);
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
// Native slider and separate editable value: both share the same value and
// have independent keyboard IDs. No paint-over of the active text input.
inline Field range(const char* label, double& value, double low, double high, double factor = 1, const char* format = "%.0f", const char* help = nullptr) {
    return {label, [&value, low, high, factor, format](float w) {
                float v = static_cast<float>(value * factor), lo = static_cast<float>(low * factor), hi = static_cast<float>(high * factor);
                bool changed = false;
                const float num = std::min(dp(metrics(false).numericWidth), w), gap = ImGui::GetStyle().ItemSpacing.x;
                if (w >= num + gap + dp(70)) {
                    ImGui::SetNextItemWidth(w - num - gap);
                    const auto track = ImGui::GetColorU32(ImGuiCol_FrameBg), fill = ImGui::GetColorU32(ImGuiCol_SliderGrab);
                    for (auto col : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}) ImGui::PushStyleColor(col, ImVec4(0, 0, 0, 0));
                    changed = ImGui::SliderFloat("##range", &v, lo, hi, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
                    ImGui::PopStyleColor(5);
                    if (ImGui::IsItemVisible()) {
                        auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                        auto* dl = ImGui::GetWindowDrawList();
                        float r = dp(4), x0 = a.x + r + 2, x1 = std::max(x0, b.x - r - 2), y = (a.y + b.y) * .5f, x = x0 + (x1 - x0) * std::clamp((v - lo) / (hi - lo), 0.f, 1.f);
                        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), track, dp(3));
                        dl->AddLine(ImVec2(x0, y), ImVec2(x, y), fill, dp(3));
                        dl->AddCircleFilled(ImVec2(x, y), r, fill);
                    }
                    ImGui::SameLine(0, gap);
                }
                ImGui::SetNextItemWidth(num);
                changed = ImGui::InputFloat("##number", &v, 0, 0, format, ImGuiInputTextFlags_CharsDecimal) || changed;
                if (changed && std::isfinite(v)) value = std::clamp(double(v) / factor, low, high);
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
    const bool horizontal = a.x >= dp(620);
    if (horizontal) {
        const float right = std::clamp(a.x * .36f, dp(244), dp(370));
        const float left = std::max(1.f, a.x - right - gap.x);
        if (ImGui::BeginChild("##main", ImVec2(left, std::max(1.f, a.y)), ImGuiChildFlags_None)) main();
        ImGui::EndChild();
        ImGui::SameLine(0, gap.x);
        if (ImGui::BeginChild("##detail", ImVec2(0, std::max(1.f, a.y)), ImGuiChildFlags_None)) detail();
        ImGui::EndChild();
    } else {
        const float height = std::max(dp(110), a.y * .47f);
        if (ImGui::BeginChild("##main", ImVec2(0, height), ImGuiChildFlags_None)) main();
        ImGui::EndChild();
        if (ImGui::BeginChild("##detail", ImVec2(0, std::max(dp(100), a.y - height - gap.y)), ImGuiChildFlags_None)) detail();
        ImGui::EndChild();
    }
    ImGui::PopID();
}
// A workspace owns the root layout and reserves exactly the footer's measured
// line count. Content has one scroll owner, no per-page height calculations.
struct Tab {
    std::string id, title;
};
inline Slot status_slot(const std::string& text, swtheme::RGB color) {
    return flexible([text, color](float w) {auto origin=ImGui::GetCursorScreenPos();auto h=ImGui::GetFrameHeight();ImGui::Dummy(ImVec2(w,h));auto* dl=ImGui::GetWindowDrawList();dl->PushClipRect(origin,ImVec2(origin.x+w,origin.y+h),true);dl->AddText(ImVec2(origin.x,origin.y+ImGui::GetStyle().FramePadding.y),ImGui::GetColorU32(swtheme::color(color)),text.c_str());dl->PopClipRect();if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",text.c_str()); }, 80, 140);
}
inline float row_height(std::initializer_list<Slot> items) {
    std::vector<Item> sizes;
    for (const auto& i : items) sizes.push_back(i.size);
    auto p = flow(ImGui::GetContentRegionAvail().x, ImGui::GetStyle().ItemSpacing.x, sizes);
    return p.empty() ? 0.f : float(p.back().line + 1) * ImGui::GetFrameHeightWithSpacing() - ImGui::GetStyle().ItemSpacing.y;
}
template <class Draw>
inline void workspace(const std::vector<Tab>& labels, int& selection, int& lastDrawn, ImTextureID mark, const char* version, Draw&& draw, std::initializer_list<Slot> footer) {
    if (mark != ImTextureID_Invalid) {
        ImGui::Image(mark, ImVec2(dp(20), dp(20)));
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(swtheme::semiboldFont, 18);
    ImGui::TextUnformatted("ShaderWall");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", version);
    const int requested = selection;
    const bool force = requested != lastDrawn;
    const float reserve = row_height(footer) + ImGui::GetStyle().ItemSpacing.y * 2 + 1;
    if (ImGui::BeginTabBar("##displays", ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_NoCloseWithMiddleMouseButton)) {
        for (size_t i = 0; i < labels.size(); ++i) {
            auto title = labels[i].title + "###" + labels[i].id;
            if (ImGui::BeginTabItem(title.c_str(), nullptr, force && requested == static_cast<int>(i) ? ImGuiTabItemFlags_SetSelected : 0)) {
                selection = static_cast<int>(i);
                if (ImGui::BeginChild("##page", ImVec2(0, -reserve), ImGuiChildFlags_None)) {
                    draw(selection);
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    if (!force || selection == requested)
        lastDrawn = selection;
    else
        selection = requested;
    ImGui::Separator();
    row(footer);
}
}

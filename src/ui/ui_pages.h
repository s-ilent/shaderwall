#pragma once
// Portable page navigation. Icons are supplied by the host so the layer carries
// no product vocabulary: a page is a name, a title, an optional subtitle and an
// optional group heading.
#include "ui_imgui.h"
#include <string>
#include <vector>
namespace swui {
struct Page {
    std::string id, title, subtitle;
    // Empty renders the row with no heading. A page grouped under a non-empty
    // string is preceded by a separator and a disabled heading, which is emitted
    // once at the first page of each run. Ungrouped pages placed between two
    // groups therefore read as members of the group above them, so a caller that
    // wants General and Library ungrouped must list them before any group.
    std::string group;
    // Stable identity for the group heading. group is displayed and may be
    // translated, so a host that localises it supplies the untranslated id here
    // or the ImGui ID stack would change with the language. Empty uses group.
    std::string groupId;
};
struct Chrome {
    const char* appName = "";
    const char* version = "";
    ImTextureID mark = ImTextureID_Invalid;
    // Called only when the navigation row is wide enough for a glyph.
    std::function<void(const Page&, ImVec2 pos, float size, ImU32 color)> icon;
};
inline bool navigation_item(const Page& page, bool selected, const Chrome& chrome) {
    ImGui::PushID(page.groupId.empty() ? page.group.c_str() : page.groupId.c_str());
    ImGui::PushID(page.id.c_str());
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
        if (l.icon > 0 && chrome.icon) chrome.icon(page, ImVec2(pos.x + l.padding, pos.y + (height - l.icon) * .5f), l.icon, text);
        const bool clipped = clipped_text(ImVec2(pos.x + l.textX, pos.y + (height - ImGui::GetTextLineHeight()) * .5f), l.textWidth, text, page.title.c_str());
        if (clipped && (ImGui::IsItemHovered() || ImGui::IsItemFocused())) ImGui::SetTooltip("%s", page.title.c_str());
    }
    ImGui::PopID();
    ImGui::PopID();
    return pressed;
}
// Renders pages in declaration order, one heading per change of group string.
// Returns the index the user asked for, which may differ from the current one.
inline int navigation(const std::vector<Page>& pages, int current, const Chrome& chrome) {
    int requested = current;
    std::string heading;
    for (size_t i = 0; i < pages.size(); ++i) {
        const auto& page = pages[i];
        if (page.group != heading) {
            heading = page.group;
            if (!heading.empty()) {
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::TextDisabled("%s", heading.c_str());
            }
        }
        if (navigation_item(page, current == static_cast<int>(i), chrome)) requested = static_cast<int>(i);
    }
    return requested;
}
}

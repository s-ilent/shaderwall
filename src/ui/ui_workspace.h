#pragma once
// Portable workspace root: identity line, grouped navigation column, page frame
// and the measured command footer. The host supplies the pages, the glyphs and
// the footer slots; this header owns the layout arithmetic between them.
#include "ui_pages.h"
#include <algorithm>
#include <vector>
namespace swui {
template <class Draw>
inline void workspace(const std::vector<Page>& pages, int& selection, int& lastDrawn, const Chrome& chrome, Draw&& draw, const std::vector<Slot>& footer) {
    if (chrome.mark != ImTextureID_Invalid) {
        ImGui::Image(chrome.mark, ImVec2(dp(20), dp(20)));
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(swtheme::semiboldFont, metrics(false).heading);
    ImGui::TextUnformatted(chrome.appName);
    ImGui::PopFont();
    const float versionX = ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(chrome.version).x;
    const float titleEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    if (versionX >= titleEnd + ImGui::GetStyle().ItemSpacing.x) {
        ImGui::SameLine(versionX);
        ImGui::TextDisabled("%s", chrome.version);
    }
    ImGui::Separator();
    const int current = selection;
    const auto avail = ImGui::GetContentRegionAvail();
    // The footer was measured before the frame; the same measurement decides the
    // body height, so a wrapped command row cannot overlap the page.
    const auto l = workspace_layout(avail.x, avail.y, row_height(footer), ImGui::GetStyle().ItemSpacing.y, scale());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(dp(7), dp(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, dp(2)));
    int requested = current;
    if (ImGui::BeginChild("##navigation", ImVec2(l.sidebar, l.body), ImGuiChildFlags_AlwaysUseWindowPadding)) requested = navigation(pages, current, chrome);
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (current >= 0 && static_cast<size_t>(current) < pages.size()) {
        const auto& page = pages[static_cast<size_t>(current)];
        ImGui::PushID(page.id.c_str());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(dp(8), dp(4)));
        if (ImGui::BeginChild("##page", ImVec2(0, l.body), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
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

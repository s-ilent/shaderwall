#pragma once
// Portable gallery presentation; thumbnail lookup is injected by the host.
// Both the Windows editor and the real-ImGui fixture use these exact widgets.
#include "gallery_model.h"
#include "ui_imgui.h"
namespace swgallery {
struct Image {
    ImTextureID texture = ImTextureID_Invalid;
    bool ready = false;
};
template <class Lookup>
inline bool card_view(const swlibrary::Entry& e, bool selected, float width, float height, float imageHeight, const swtheme::Palette& palette, Lookup&& lookup) {
    auto key = e.folder.u8string();
    ImGui::PushID(key.c_str());
    const auto a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + width, a.y + height);
    bool pressed = ImGui::InvisibleButton("##wallpaper", ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    if (ImGui::IsItemVisible()) {
        auto* dl = ImGui::GetWindowDrawList();
        const float font = ImGui::GetFontSize(), pad = std::min(swui::dp(3), width * .1f), round = ImGui::GetStyle().FrameRounding;
        const auto tint = [&](swtheme::RGB c) { return ImGui::GetColorU32(swtheme::color(c)); };
        if (selected || ImGui::IsItemHovered()) dl->AddRectFilled(a, b, tint(selected ? swtheme::readable_tint(palette.control, palette.accent, palette.text, .20) : palette.surface), round);
        const ImVec2 lo(a.x + pad, a.y + pad), hi(b.x - pad, a.y + pad + imageHeight);
        dl->AddRectFilled(lo, hi, tint(palette.control), round);
        auto tex = lookup(e);
        if (tex.texture != ImTextureID_Invalid)
            dl->AddImageRounded(tex.texture, lo, hi, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, round);
        else {
            const char* label = tex.ready ? "No thumbnail" : "Loading...";
            auto extent = ImGui::CalcTextSize(label);
            dl->PushClipRect(lo, hi, true);
            dl->AddText(ImVec2(std::max(lo.x, lo.x + (hi.x - lo.x - extent.x) * .5f), lo.y + (hi.y - lo.y - extent.y) * .5f), tint(palette.muted), label);
            dl->PopClipRect();
        }
        dl->PushClipRect(ImVec2(lo.x, hi.y), ImVec2(hi.x, b.y), true);
        dl->AddText(ImVec2(lo.x, hi.y + pad), tint(palette.text), e.title.c_str());
        const auto meta = std::string(e.hdr ? "HDR" : "SDR") + "  /  " + swlibrary::extension(e.payload).substr(1);
        dl->AddText(ImVec2(lo.x, hi.y + pad + font + swui::dp(1)), tint(palette.muted), meta.c_str());
        dl->PopClipRect();
        if (selected) dl->AddRect(a, b, tint(palette.accent), round, 0, swui::dp(1.5f));
        if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(e.title.c_str());
            ImGui::TextDisabled("%s", meta.c_str());
            ImGui::EndTooltip();
        }
    }
    ImGui::PopID();
    return pressed;
}
template <class Lookup>
inline int grid_view(const std::vector<swlibrary::Entry>& entries, const std::vector<size_t>& indices, int selected, const swtheme::Palette& palette, Lookup&& lookup) {
    const float font = ImGui::GetFontSize(), gap = ImGui::GetStyle().ItemSpacing.x;
    const auto l = layout(ImGui::GetContentRegionAvail().x, gap, swui::dp(swui::metrics(false).thumbnail));
    const float pad = std::min(swui::dp(3), l.width * .1f), imageHeight = (l.width - pad * 2) * 9.f / 16.f;
    const float height = imageHeight + pad * 3 + font * 2 + swui::dp(2);
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(rows(indices.size(), l.columns)), height + ImGui::GetStyle().ItemSpacing.y);
    int result = selected;
    while (clip.Step())
        for (int row = clip.DisplayStart; row < clip.DisplayEnd; ++row)
            for (size_t col = 0; col < l.columns; ++col) {
                size_t pos = static_cast<size_t>(row) * l.columns + col;
                if (pos >= indices.size()) break;
                auto i = indices[pos];
                if (col) ImGui::SameLine(0, gap);
                if (card_view(entries[i], result == static_cast<int>(i), l.width, height, imageHeight, palette, lookup)) result = static_cast<int>(i);
            }
    return result;
}
inline void toolbar(std::string& filter, int& mode, std::function<void()> refresh, std::function<void()> import) {
    swui::row({swui::flexible([&](float w) {ImGui::SetNextItemWidth(w);ImGui::InputTextWithHint("##library-search","Search wallpapers",&filter); }, 100, 160), swui::fixed([&](float w) {ImGui::SetNextItemWidth(w);const char* modes[]{"All modes","SDR only","HDR only"};ImGui::Combo("##output-filter",&mode,modes,3); }, 104), swui::button("Refresh", std::move(refresh)), swui::button("Import...", std::move(import))});
}
}

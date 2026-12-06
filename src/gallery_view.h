#pragma once
// Portable gallery presentation; thumbnail lookup is injected by the host.
// Both the Windows editor and the real-ImGui fixture use these exact widgets.
#include "gallery_model.h"
#include "ui_imgui.h"
#include <type_traits>
namespace swgallery {
struct Image {
    ImTextureID texture = ImTextureID_Invalid;
    bool ready = false;
};
inline void draw_thumbnail(ImVec2 lo, ImVec2 hi, const Image& image, const swtheme::Palette& palette, const char* missing = "No thumbnail") {
    auto* dl = ImGui::GetWindowDrawList();
    const float round = ImGui::GetStyle().FrameRounding;
    const auto tint = [&](swtheme::RGB c) { return ImGui::GetColorU32(swtheme::color(c)); };
    dl->AddRectFilled(lo, hi, tint(palette.control), round);
    if (image.texture != ImTextureID_Invalid) {
        dl->AddImageRounded(image.texture, lo, hi, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, round);
    } else {
        const char* label = image.ready ? missing : "Loading...";
        const auto extent = ImGui::CalcTextSize(label);
        const float pad = std::min(swui::dp(4), (hi.x - lo.x) * .1f);
        const float x = std::max(lo.x + pad, lo.x + (hi.x - lo.x - extent.x) * .5f);
        const float y = lo.y + (hi.y - lo.y - ImGui::GetTextLineHeight()) * .5f;
        dl->PushClipRect(lo, hi, true);
        swui::clipped_text(ImVec2(x, y), hi.x - pad - x, tint(palette.muted), label);
        dl->PopClipRect();
    }
}
// Use the existing cache through a lazy lookup. A hidden row cannot trigger an upload.
template <class Lookup>
inline void thumbnail_view(ImVec2 size, const swtheme::Palette& palette, Lookup&& lookup, const char* missing = "No thumbnail") {
    const auto lo = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    if (ImGui::IsItemVisible()) {
        const ImVec2 hi(lo.x + size.x, lo.y + size.y);
        if constexpr (std::is_invocable_v<Lookup, ImVec2, ImVec2>)
            draw_thumbnail(lo, hi, lookup(lo, hi), palette, missing);
        else
            draw_thumbnail(lo, hi, lookup(), palette, missing);
    }
}
template <class Lookup>
inline bool card_view(const swlibrary::Entry& e, bool selected, float width, float height, float imageHeight, const swtheme::Palette& palette, Lookup&& lookup, bool compact = false) {
    auto key = e.folder.u8string();
    ImGui::PushID(key.c_str());
    const auto a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + width, a.y + height);
    bool pressed = ImGui::InvisibleButton("##wallpaper", ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    if (ImGui::IsItemVisible()) {
        auto* dl = ImGui::GetWindowDrawList();
        const float font = ImGui::GetFontSize(), pad = std::min(swui::dp(3), width * .1f), round = ImGui::GetStyle().FrameRounding;
        const auto tint = [&](swtheme::RGB c) { return ImGui::GetColorU32(swtheme::color(c)); };
        const auto fill = selected ? swtheme::readable_tint(palette.surface, palette.accent, palette.muted, .20) : ImGui::IsItemHovered() ? swtheme::readable_tint(palette.surface, palette.text, palette.muted, .09)
                                                                                                                                          : palette.surface;
        dl->AddRectFilled(a, b, tint(fill), round);
        const ImVec2 lo(a.x + pad, a.y + pad), hi(b.x - pad, a.y + pad + imageHeight);
        if constexpr (std::is_invocable_v<Lookup, const swlibrary::Entry&, ImVec2, ImVec2>)
            draw_thumbnail(lo, hi, lookup(e, lo, hi), palette);
        else
            draw_thumbnail(lo, hi, lookup(e), palette);
        dl->PushClipRect(ImVec2(lo.x, hi.y), ImVec2(hi.x, b.y), true);
        const bool clipped = swui::clipped_text(ImVec2(lo.x, hi.y + pad), hi.x - lo.x, tint(palette.text), e.title.c_str());
        auto format = swlibrary::extension(e.payload).substr(1);
        for (auto& c : format)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        const auto meta = std::string(e.hdr ? "HDR" : "SDR") + (compact ? "" : u8" · " + format);
        swui::clipped_text(ImVec2(lo.x, hi.y + pad + font + swui::dp(1)), hi.x - lo.x, tint(palette.muted), meta.c_str());
        dl->PopClipRect();
        const bool focused = ImGui::IsItemFocused();
        dl->AddRect(a, b, tint(selected || focused ? palette.accent : palette.border), round, 0, selected || focused ? std::max(1.f, swui::dp(1.5f)) : 1.f);
        if (clipped) swui::help_tip(e.title.c_str());
    }
    ImGui::PopID();
    return pressed;
}
template <class Lookup>
inline int grid_view(const std::vector<swlibrary::Entry>& entries, const std::vector<size_t>& indices, int selected, const swtheme::Palette& palette, Lookup&& lookup, bool compact = false) {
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
                if (card_view(entries[i], result == static_cast<int>(i), l.width, height, imageHeight, palette, lookup, compact)) result = static_cast<int>(i);
            }
    return result;
}
// A bounded inline picker, not a modal or a navigation destination. Both
// configuration pages use the same gallery card and thumbnail cache as Library.
template <class Lookup>
inline int picker(const std::vector<swlibrary::Entry>& entries, std::string& filter, int selected, const swtheme::Palette& palette, Lookup&& lookup) {
    ImGui::PushID("inline-wallpaper-picker");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Search wallpapers", &filter);
    const auto indices = filtered(entries, filter, Mode::all);
    if (indices.empty()) {
        swui::caption(entries.empty() ? "Import wallpapers in Library." : "No matching wallpapers.");
    } else {
        // Keep shader parameters below the picker reachable even with a large library.
        const auto& style = ImGui::GetStyle();
        // Always reserve a scrollbar gutter so the measured and drawn widths agree.
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - style.ScrollbarSize);
        const auto l = layout(width, style.ItemSpacing.x, swui::dp(swui::metrics(false).thumbnail));
        const float pad = std::min(swui::dp(3), l.width * .1f);
        const float rowHeight = (l.width - pad * 2) * 9.f / 16.f + pad * 3 + ImGui::GetFontSize() * 2 + swui::dp(2);
        const auto visibleRows = std::min(size_t(3), rows(indices.size(), l.columns));
        const float height = std::ceil(float(visibleRows) * rowHeight + float(visibleRows - 1) * style.ItemSpacing.y + 1.f);
        if (ImGui::BeginChild("##wallpapers", ImVec2(0, height), ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar))
            selected = grid_view(entries, indices, selected, palette, lookup, true);
        ImGui::EndChild();
    }
    ImGui::PopID();
    return selected;
}
inline void toolbar(std::string& filter, int& mode, std::function<void()> refresh, std::function<void()> import) {
    swui::row({swui::flexible([&](float w) {ImGui::SetNextItemWidth(w);ImGui::InputTextWithHint("##library-search","Search wallpapers",&filter); }, 100, 160), swui::fixed([&](float w) {ImGui::SetNextItemWidth(w);const char* modes[]{"All modes","SDR","HDR"};ImGui::Combo("##output-filter",&mode,modes,3); }, 104), swui::button("Refresh", std::move(refresh), true, nullptr, "Rescan the Library and retry missing thumbnails."), swui::button("Import...", std::move(import), true, nullptr, "Add a shader to the Library.")});
}
}

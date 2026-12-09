#pragma once
// Portable time-series presentation: an axis-gridded line chart with a primary
// and an optional secondary series, gap handling, a hover readout and a state
// band strip. The host supplies samples through SeriesView, so no sample struct,
// unit or state enumeration from a specific product reaches this header.
#include "ui_imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
namespace swui {
// A window of samples ordered oldest to newest. Indices are valid for [0, count).
struct SeriesView {
    std::size_t count = 0;
    std::uint64_t windowMs = 120000;
    // Sampling cadence above which two samples are not joined by a line.
    std::uint64_t gapMs = 2500;
    // Returns the sample tick, or 0 when out of range. Must be non-decreasing.
    std::uint64_t (*tick)(const void*, std::size_t) = nullptr;
    // A negative value means the measurement is unavailable at that sample.
    double (*primary)(const void*, std::size_t) = nullptr;
    double (*secondary)(const void*, std::size_t) = nullptr;
    // Non-zero marks an interval the host wants banded, for example a suspension.
    unsigned (*band)(const void*, std::size_t) = nullptr;
    const void* data = nullptr;
};
inline bool consecutive(std::uint64_t a, std::uint64_t b, std::uint64_t gapMs) { return b > a && b - a <= gapMs; }
inline float x_for(std::uint64_t tick, std::uint64_t end, float x, float width, std::uint64_t windowMs) {
    const double age = end >= tick ? double(end - tick) : 0.;
    return x + width * static_cast<float>(1. - std::min(1., age / double(windowMs ? windowMs : 1)));
}
inline void right_caption(const char* text) {
    const float w = ImGui::CalcTextSize(text).x;
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetCursorPosX() + w <= right) ImGui::SetCursorPosX(right - w);
    ImGui::TextDisabled("%s", text);
}
// The secondary series is drawn muted behind the primary, which is the accent.
// A single high sample decides the visible range, so the scale does not move on
// every frame.
inline int plot(const char* title, const char* unit, const char* secondaryLabel, const SeriesView& s, std::uint64_t end,
    double floorValue, const swtheme::Palette& c, const char* unavailable, const char* help = nullptr) {
    int vertices = 0;
    if (s.count == 0 || !s.tick || !s.primary) return 0;
    const auto tint = [](swtheme::RGB v) { return ImGui::GetColorU32(swtheme::color(v)); };
    ImGui::PushStyleColor(ImGuiCol_ChildBg, swtheme::color(c.surface));
    ImGui::PushID(title);
    if (ImGui::BeginChild("##metric", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar)) {
        ImGui::TextDisabled("%s", title);
        help_tip(help);
        const std::size_t last = s.count - 1;
        const double latest = s.primary(s.data, last);
        const double other = s.secondary ? s.secondary(s.data, last) : -1.;
        ImGui::PushFont(swtheme::semiboldFont, 30);
        if (latest >= 0)
            ImGui::Text(std::strcmp(unit, "ms/frame") == 0 ? "%.3f" : "%.2f", latest);
        else
            ImGui::TextUnformatted("--"); // locale-audit: ignore empty-range placeholder
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", unit);
        if (other >= 0 && secondaryLabel) {
            char caption[96];
            std::snprintf(caption, sizeof caption, "%s %.3f", secondaryLabel, other);
            if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize(caption).x + ImGui::GetStyle().ItemSpacing.x) {
                ImGui::SameLine();
                right_caption(caption);
            } else
                ImGui::TextDisabled("%s", caption);
        }
        double high = floorValue;
        for (std::size_t i = 0; i < s.count; ++i) {
            high = std::max(high, s.primary(s.data, i));
            if (s.secondary) high = std::max(high, s.secondary(s.data, i));
        }
        high *= 1.1;
        const auto pos = ImGui::GetCursorScreenPos();
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x), height = std::max(64.f, 6.5f * ImGui::GetFontSize());
        ImGui::Dummy(ImVec2(width, height));
        auto* dl = ImGui::GetWindowDrawList();
        const int before = dl->VtxBuffer.Size;
        for (unsigned i = 0; i <= 4; ++i) {
            const float y = pos.y + height * static_cast<float>(i) / 4.f;
            dl->AddLine(ImVec2(pos.x, y), ImVec2(pos.x + width, y), tint(swtheme::blend(c.surface, c.border, .65)));
        }
        dl->PushClipRect(pos, ImVec2(pos.x + width, pos.y + height), true);
        if (s.band)
            for (std::size_t i = 0; i < s.count; ++i) {
                if (!s.band(s.data, i)) continue;
                const auto tick = s.tick(s.data, i);
                const auto until = i + 1 < s.count && consecutive(tick, s.tick(s.data, i + 1), s.gapMs) ? s.tick(s.data, i + 1) : std::min(end, tick + 1000);
                const float x = x_for(tick, end, pos.x, width, s.windowMs), right = x_for(until, end, pos.x, width, s.windowMs);
                if (right > x) dl->AddRectFilled(ImVec2(x, pos.y), ImVec2(right, pos.y + height), tint(swtheme::blend(c.surface, c.warning, .09)));
            }
        auto line = [&](double (*get)(const void*, std::size_t), ImU32 col, float thickness) {
            bool have = false;
            std::uint64_t prev = 0;
            ImVec2 pt{};
            for (std::size_t i = 0; i < s.count; ++i) {
                const double v = get(s.data, i);
                if (v < 0) {
                    have = false;
                    continue;
                }
                const auto tick = s.tick(s.data, i);
                ImVec2 at(x_for(tick, end, pos.x, width, s.windowMs), pos.y + height * (1.f - static_cast<float>(std::clamp(v / high, 0., 1.))));
                if (have && consecutive(prev, tick, s.gapMs))
                    dl->AddLine(pt, at, col, thickness);
                else
                    dl->AddCircleFilled(at, 1.8f, col);
                pt = at;
                prev = tick;
                have = true;
            }
        };
        if (s.secondary) line(s.secondary, tint(swtheme::blend(c.surface, c.muted, .6)), 1.4f);
        line(s.primary, tint(c.accent), 2.8f);
        if (ImGui::IsItemHovered()) {
            const float cursor = std::clamp(ImGui::GetMousePos().x, pos.x, pos.x + width);
            dl->AddLine(ImVec2(cursor, pos.y), ImVec2(cursor, pos.y + height), tint(c.muted));
            const auto age = static_cast<std::uint64_t>((1. - double(cursor - pos.x) / width) * double(s.windowMs));
            const std::uint64_t tick = end >= age ? end - age : 0;
            std::size_t nearest = s.count, distance = s.gapMs + 1;
            for (std::size_t i = 0; i < s.count; ++i) {
                const auto t = s.tick(s.data, i);
                const std::uint64_t d = t > tick ? t - tick : tick - t;
                if (d < distance) {
                    nearest = i;
                    distance = d;
                }
            }
            if (nearest < s.count) {
                const auto t = s.tick(s.data, nearest);
                ImGui::BeginTooltip();
                ImGui::Text("%.1f s ago", double(end >= t ? end - t : 0) / 1000.);
                const double v = s.primary(s.data, nearest), b = s.secondary ? s.secondary(s.data, nearest) : -1.;
                if (v >= 0)
                    ImGui::Text("Measured %.4g %s", v, unit);
                else
                    ImGui::TextUnformatted(unavailable);
                if (b >= 0 && secondaryLabel) ImGui::Text("%s %.4g %s", secondaryLabel, b, unit);
                ImGui::EndTooltip();
            }
        }
        dl->PopClipRect();
        vertices = dl->VtxBuffer.Size - before;
        ImGui::TextDisabled("-%g s", double(s.windowMs) / 1000.);
        ImGui::SameLine();
        right_caption("Now");
        ImGui::TextDisabled("Range 0 - %.3g %s", high, unit);
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopStyleColor();
    return vertices;
}
}

#pragma once
#include "diagnostic_model.h"
#include "ui/theme_imgui.h"
#include "editor_layout.h"
#include "ui/ui_imgui.h"
#include <cstdio>
namespace swdiag {
inline ImU32 ink(swtheme::RGB c) { return ImGui::ColorConvertFloat4ToU32(swtheme::color(c)); }
inline float x_for(uint64_t tick, uint64_t end, float x, float width) {
    double age = end >= tick ? double(end - tick) : 0.;
    return x + width * static_cast<float>(1. - std::min(1., age / double(historyMs)));
}
inline void right_caption(const char* text) {
    float w = ImGui::CalcTextSize(text).x;
    float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetCursorPosX() + w <= right) ImGui::SetCursorPosX(right - w);
    ImGui::TextDisabled("%s", text);
}
// Cards use actual ImGui text, no bitmap mockup. Peak/target remains available as
// a secondary series, while the latest measured value gets visual priority.
template <class F, class G>
inline int plot(const char* title, const char* unit, const char* secondaryLabel, const std::deque<Sample>& data, uint64_t end, F first, G second, double floor, const swtheme::Palette& c, const char* help = nullptr) {
    int vertices = 0;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, swtheme::color(c.surface));
    ImGui::PushID(title);
    if (ImGui::BeginChild("##metric", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar)) {
        ImGui::TextDisabled("%s", title);
        swui::help_tip(help);
        const double latest = first(data.back().row), other = second(data.back().row);
        ImGui::PushFont(swtheme::semiboldFont, 30);
        if (latest >= 0)
            ImGui::Text(std::strcmp(unit, "ms/frame") == 0 ? "%.3f" : "%.2f", latest);
        else
            ImGui::TextUnformatted("--");
        ImGui::PopFont();
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("GPU samples: %u | draw intervals: %u", data.back().row.gpuSamples, data.back().row.intervalSamples);
            ImGui::EndTooltip();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", unit);
        if (other >= 0) {
            char caption[96];
            std::snprintf(caption, sizeof caption, "%s %.3f", secondaryLabel, other);
            if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize(caption).x + ImGui::GetStyle().ItemSpacing.x) {
                ImGui::SameLine();
                right_caption(caption);
            } else
                ImGui::TextDisabled("%s", caption);
        }
        double high = floor;
        for (const auto& s : data) high = std::max(high, std::max(first(s.row), second(s.row)));
        high *= 1.1;
        const auto pos = ImGui::GetCursorScreenPos();
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x), height = swlayout::chart_height(ImGui::GetFontSize());
        ImGui::Dummy(ImVec2(width, height));
        auto* dl = ImGui::GetWindowDrawList();
        const int before = dl->VtxBuffer.Size;
        for (unsigned i = 0; i <= 4; ++i) {
            float y = pos.y + height * static_cast<float>(i) / 4.f;
            dl->AddLine(ImVec2(pos.x, y), ImVec2(pos.x + width, y), ink(swtheme::blend(c.surface, c.border, .65)));
        }
        dl->PushClipRect(pos, ImVec2(pos.x + width, pos.y + height), true);
        for (size_t i = 0; i < data.size(); ++i) {
            const auto& s = data[i];
            if (s.row.state == State::Rendering || s.row.state == State::Static) continue;
            auto until = i + 1 < data.size() && contiguous(s.tick, data[i + 1].tick) ? data[i + 1].tick : std::min(end, s.tick + 1000);
            float x = x_for(s.tick, end, pos.x, width), right = x_for(until, end, pos.x, width);
            if (right > x) dl->AddRectFilled(ImVec2(x, pos.y), ImVec2(right, pos.y + height), ink(swtheme::blend(c.surface, c.warning, .09)));
        }
        auto line = [&](auto get, ImU32 col, float thickness) {bool have=false;uint64_t prev=0;ImVec2 pt{};for(const auto& s:data){const double v=get(s.row);if(v<0){have=false;continue;}ImVec2 at(x_for(s.tick,end,pos.x,width),pos.y+height*(1.f-static_cast<float>(std::clamp(v/high,0.,1.))));if(have&&contiguous(prev,s.tick))dl->AddLine(pt,at,col,thickness);else dl->AddCircleFilled(at,1.8f,col);pt=at;prev=s.tick;have=true;} };
        line(second, ink(swtheme::blend(c.surface, c.muted, .6)), 1.4f);
        line(first, ink(c.accent), 2.8f);
        if (ImGui::IsItemHovered()) {
            float cursor = std::clamp(ImGui::GetMousePos().x, pos.x, pos.x + width);
            dl->AddLine(ImVec2(cursor, pos.y), ImVec2(cursor, pos.y + height), ink(c.muted));
            auto age = static_cast<uint64_t>((1. - double(cursor - pos.x) / width) * historyMs);
            uint64_t tick = end >= age ? end - age : 0;
            const Sample* nearest = nullptr;
            uint64_t distance = 1501;
            for (const auto& s : data) {
                uint64_t d = s.tick > tick ? s.tick - tick : tick - s.tick;
                if (d < distance) {
                    nearest = &s;
                    distance = d;
                }
            }
            if (nearest) {
                ImGui::BeginTooltip();
                ImGui::Text("%.1f s ago", double(end >= nearest->tick ? end - nearest->tick : 0) / 1000.);
                double v = first(nearest->row), b = second(nearest->row);
                if (v >= 0)
                    ImGui::Text("Measured %.4g %s", v, unit);
                else
                    ImGui::TextUnformatted("Measurement unavailable");
                if (b >= 0) ImGui::Text("%s %.4g %s", secondaryLabel, b, unit);
                ImGui::EndTooltip();
            }
        }
        dl->PopClipRect();
        vertices = dl->VtxBuffer.Size - before;
        ImGui::TextDisabled("-120 s");
        ImGui::SameLine();
        right_caption("Now");
        ImGui::TextDisabled("Range 0 - %.3g %s", high, unit);
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopStyleColor();
    return vertices;
}
inline swtheme::RGB state_color(State s, const swtheme::Palette& c) {
    switch (s) {
    case State::Rendering: return c.success;
    case State::Static: return c.accent;
    case State::Disconnected:
    case State::Recovering: return c.error;
    default: return c.warning;
    }
}
inline void timeline(const std::deque<Sample>& data, uint64_t end, const swtheme::Palette& c) {
    ImGui::TextUnformatted("Pause history");
    swui::help_tip("Rendering and pause states recorded over the last 120 seconds.");
    auto pos = ImGui::GetCursorScreenPos();
    float w = std::max(1.f, ImGui::GetContentRegionAvail().x), h = ImGui::GetFontSize() * .85f;
    ImGui::Dummy(ImVec2(w, h));
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ink(c.control), h * .5f);
    for (size_t i = 0; i < data.size(); ++i) {
        auto& s = data[i];
        uint64_t until = i + 1 < data.size() && contiguous(s.tick, data[i + 1].tick) ? data[i + 1].tick : std::min(end, s.tick + 1000);
        float x = x_for(s.tick, end, pos.x, w), right = x_for(until, end, pos.x, w);
        if (right > x)
            dl->AddRectFilled(ImVec2(x, pos.y), ImVec2(right, pos.y + h), ink(state_color(s.row.state, c)));
        else
            dl->AddLine(ImVec2(x, pos.y), ImVec2(x, pos.y + h), ink(state_color(s.row.state, c)));
    }
    if (ImGui::IsItemHovered()) {
        double ratio = std::clamp(double(ImGui::GetMousePos().x - pos.x) / w, 0., 1.);
        uint64_t age = static_cast<uint64_t>((1. - ratio) * historyMs);
        uint64_t tick = end >= age ? end - age : 0;
        for (auto it = data.rbegin(); it != data.rend(); ++it) {
            if (it->tick <= tick && tick - it->tick <= 2500) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(state_name(it->row.state));
                if (it->reasons) ImGui::Text("Global:%s%s%s%s%s%s", it->reasons & 1 ? " fullscreen" : "", it->reasons & 2 ? " application" : "", it->reasons & 4 ? " GPU workload" : "", it->reasons & 8 ? " GPU warmup" : "", it->reasons & 16 ? " screensaver" : "", it->reasons & 32 ? " Steam game" : "");
                ImGui::EndTooltip();
                break;
            }
        }
    }
    ImGui::TextColored(swtheme::color(state_color(data.back().row.state, c)), "%s", state_name(data.back().row.state));
    ImGui::TextDisabled("Green: rendering / accent: static / amber: suspended / red: unavailable");
}
inline int graphs(const History& history, unsigned slot, uint64_t end, const swtheme::Palette& c) {
    if (slot >= maxOutputs || history.series[slot].empty()) {
        ImGui::TextDisabled("Waiting for samples...");
        return 0;
    }
    const auto& data = history.series[slot];
    int vertices = plot("Presentation rate", "FPS", "Target", data, end, [](const Row& v) { return v.fps; }, [](const Row& v) { return v.target; }, 1., c, "Number of wallpaper frames presented per second.");
    vertices += plot("GPU execution time", "ms/frame", "Peak", data, end, [](const Row& v) { return v.gpuMean; }, [](const Row& v) { return v.gpuMax; }, .01, c, "Time spent executing wallpaper GPU commands, excluding desktop composition.");
    vertices += plot("CPU draw-start interval", "ms", "Peak", data, end, [](const Row& v) { return v.intervalMean; }, [](const Row& v) { return v.intervalMax; }, 1., c, "Time between consecutive wallpaper draw starts. This is not display scanout timing.");
    timeline(data, end, c);
    return vertices;
}
}

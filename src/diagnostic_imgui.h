#pragma once
// ShaderWall diagnostic presentation: the product maps its own samples onto the
// portable plot, and keeps the wording, units and state vocabulary here.
#include "diagnostic_model.h"
#include "editor_layout.h"
#include "language_model.h"
#include "ui/ui_imgui.h"
#include "ui/ui_plot.h"
#include "ui/theme_imgui.h"
#include <cstdio>
namespace swdiag {
inline ImU32 ink(swtheme::RGB c) { return ImGui::ColorConvertFloat4ToU32(swtheme::color(c)); }
inline swtheme::RGB state_color(State s, const swtheme::Palette& c) {
    switch (s) {
    case State::Rendering: return c.success;
    case State::Static: return c.accent;
    case State::Disconnected:
    case State::Recovering: return c.error;
    default: return c.warning;
    }
}
namespace detail {
using Samples = std::deque<Sample>;
inline std::uint64_t tick_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).tick; }
inline double fps_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.fps; }
inline double target_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.target; }
inline double gpu_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.gpuMean; }
inline double gpuMax_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.gpuMax; }
inline double interval_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.intervalMean; }
inline double intervalMax_of(const void* p, std::size_t i) { return static_cast<const Samples*>(p)->at(i).row.intervalMax; }
// A band marks every sample the engine was not presenting, which is the
// suspension and failure history.
inline unsigned band_of(const void* p, std::size_t i) {
    const auto s = static_cast<const Samples*>(p)->at(i).row.state;
    return s == State::Rendering || s == State::Static ? 0u : 1u;
}
inline swui::SeriesView view(const Samples& data, double (*a)(const void*, std::size_t), double (*b)(const void*, std::size_t)) {
    swui::SeriesView v;
    v.count = data.size();
    v.windowMs = historyMs;
    v.gapMs = 2500;
    v.tick = tick_of;
    v.primary = a;
    v.secondary = b;
    v.band = band_of;
    v.data = &data;
    return v;
}
}
// The four classes the band collapses the states into, named as states and drawn
// in their own colours. Naming a palette slot would be wrong: the accent is the
// user's choice, so "accent: static" would literally describe a colour that does
// not appear.
inline void state_legend(const swtheme::Palette& c, const swlang::Localisation& loc) {
    struct Entry {
        State state;
        const char* name;
    };
    static constexpr Entry classes[] = {{State::Rendering, N_("Rendering")}, {State::Static, N_("Static")}, {State::GlobalPause, N_("Paused")}, {State::Disconnected, N_("Unavailable")}};
    for (int i = 0; i < 4; ++i) {
        if (i) {
            ImGui::SameLine();
            ImGui::TextDisabled("·"); // locale-audit: ignore separator
            ImGui::SameLine();
        }
        ImGui::TextColored(swtheme::color(state_color(classes[i].state, c)), "%s", loc.tr(classes[i].name).c_str());
    }
}
inline void timeline(const std::deque<Sample>& data, uint64_t end, const swtheme::Palette& c, const swlang::Localisation& loc) {
    ImGui::TextUnformatted(loc.tri("diag.pause-history", "Pause history").c_str());
    swui::help_tip(loc.tri("diag.pause-history.help", "Rendering and pause states recorded over the last 120 seconds.").c_str());
    auto pos = ImGui::GetCursorScreenPos();
    float w = std::max(1.f, ImGui::GetContentRegionAvail().x), h = ImGui::GetFontSize() * .85f;
    ImGui::Dummy(ImVec2(w, h));
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ink(c.control), h * .5f);
    for (size_t i = 0; i < data.size(); ++i) {
        auto& s = data[i];
        uint64_t until = i + 1 < data.size() && contiguous(s.tick, data[i + 1].tick) ? data[i + 1].tick : std::min(end, s.tick + 1000);
        float x = swui::x_for(s.tick, end, pos.x, w, historyMs), right = swui::x_for(until, end, pos.x, w, historyMs);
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
                ImGui::TextUnformatted(loc.tr(state_name(it->row.state)).c_str());
                if (it->reasons) ImGui::Text("Global:%s%s%s%s%s%s", it->reasons & 1 ? " fullscreen" : "", it->reasons & 2 ? " application" : "", it->reasons & 4 ? " GPU workload" : "", it->reasons & 8 ? " GPU warmup" : "", it->reasons & 16 ? " screensaver" : "", it->reasons & 32 ? " Steam game" : "");
                ImGui::EndTooltip();
                break;
            }
        }
    }
    ImGui::TextColored(swtheme::color(state_color(data.back().row.state, c)), "%s", loc.tr(state_name(data.back().row.state)).c_str());
    state_legend(c, loc);
}
inline int graphs(const History& history, unsigned slot, uint64_t end, const swtheme::Palette& c, const swlang::Localisation& loc) {
    if (slot >= maxOutputs || history.series[slot].empty()) {
        ImGui::TextDisabled("%s", loc.tri("diag.waiting", "Waiting for samples...").c_str());
        return 0;
    }
    const auto& data = history.series[slot];
    int vertices = swui::plot(loc.tri("diag.presentation-rate", "Presentation rate").c_str(), loc.tri("unit.fps", "FPS").c_str(), loc.tri("diag.target", "Target").c_str(), detail::view(data, detail::fps_of, detail::target_of), end, 1., c, loc.tri("diag.measurement-unavailable", "Measurement unavailable").c_str(), loc.tri("diag.presentation-rate.help", "Number of wallpaper frames presented per second.").c_str());
    vertices += swui::plot(loc.tri("diag.gpu-time", "GPU execution time").c_str(), loc.tri("unit.ms-per-frame", "ms/frame").c_str(), loc.tri("diag.peak", "Peak").c_str(), detail::view(data, detail::gpu_of, detail::gpuMax_of), end, .01, c, loc.tri("diag.measurement-unavailable", "Measurement unavailable").c_str(), loc.tri("diag.gpu-time.help", "Time spent executing wallpaper GPU commands, excluding desktop composition.").c_str());
    vertices += swui::plot(loc.tri("diag.draw-start", "CPU draw-start interval").c_str(), loc.tri("unit.ms", "ms").c_str(), loc.tri("diag.peak", "Peak").c_str(), detail::view(data, detail::interval_of, detail::intervalMax_of), end, 1., c, loc.tri("diag.measurement-unavailable", "Measurement unavailable").c_str(), loc.tri("diag.draw-start.help", "Time between consecutive wallpaper draw starts. This is not display scanout timing.").c_str());
    timeline(data, end, c, loc);
    return vertices;
}
}

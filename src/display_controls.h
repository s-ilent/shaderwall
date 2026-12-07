#pragma once
// Platform-free shared application view: settings fields are declared once,
// consumed by both the Windows editor and the portable real-ImGui test harness.
#include "settings.h"
#include "ui/ui_imgui.h"
namespace swui {
inline Field enabled_field(Field f, bool enabled, const char* reason) {
    if (!enabled) {
        auto draw = std::move(f.draw);
        f.draw = [draw = std::move(draw)](float w) { ImGui::BeginDisabled(); draw(w); ImGui::EndDisabled(); };
        f.help = reason;
    }
    return f;
}
inline Field frame_rate(double& fps, double refreshHz = swrefresh::fallbackHz) { return range("Frame rate (FPS)", fps, 1, swrefresh::sanitize(refreshHz), 1, "%.2f", "Maximum wallpaper frame rate, limited by the display's refresh rate. Lower values reduce resource consumption."); }
inline Field render_scale(double& value) { return range("Render scale (%)", value, .1, 1, 100, "%.0f", "Render at a percentage of the display's resolution and upscale the result. At 50%, the shader renders one quarter as many pixels."); }
inline Field wallpaper_brightness(double& value) {
    return {"Wallpaper brightness (EV)", [&value](float w) {
                numeric_pair(w, ImGuiDataType_Double, value, swexposure::minimumEV, swexposure::maximumEV, "%.2f");
                if (ImGui::BeginPopupContextItem("##exposure-reset")) {
                    if (ImGui::MenuItem("Restore default", nullptr, false, value != 0)) value = 0;
                    ImGui::EndPopup();
                }
            },
        "Linear-light exposure for this display, independent of the wallpaper. 0 EV is unchanged. Right-click to reset."};
}
// HDR is permitted by the profile and possible only when Windows reports HDR
// active on that display. Every decision that changes output — the default
// shader, the exposure controls and the captions — keys on this, not on the
// permission alone.
inline bool hdr_effective(bool allowHdr, int osState) noexcept { return allowHdr && osState == 1; }
inline Field allow_hdr(bool& hdr) { return toggle("Allow HDR", hdr, "Allow HDR wallpapers to render in HDR when Windows HDR is enabled. Otherwise, use SDR output."); }
inline Field hdr_output(bool& packed, bool enabled = true) {
    return enabled_field({"HDR output format", [&packed](float w) {ImGui::SetNextItemWidth(w);int choice=packed?0:1;if(ImGui::Combo("##value",&choice,"Packed PQ (10-bit)\0FP16 scRGB\0"))packed=choice==0; }, "Packed PQ uses less backbuffer memory. FP16 scRGB uses a higher-precision linear format."}, enabled, "Enable Allow HDR to change this setting.");
}
inline void display_controls(swsettings::Settings& s, double sharedBudget = 0, bool graph = false, bool cursorKnown = false, bool usesCursor = false, bool supportsExposure = true, double refreshHz = swrefresh::fallbackHz) {
    form("display", {frame_rate(s.fps, refreshHz), render_scale(s.scale), enabled_field(wallpaper_brightness(s.exposureEV), supportsExposure, "This compiled shader does not support wallpaper exposure. Recompile or reimport its source."), allow_hdr(s.hdr)});
    form("output", {hdr_output(s.packedHDR, s.hdr), toggle("Cursor interaction", s.cursorInput, cursorKnown && !usesCursor ? "The selected shader does not support cursor input." : "Allow compatible shaders to receive the pointer position and mouse button state on this display."), toggle("High-precision SDR", s.highPrecisionSDR, "Use a higher-precision output format on compatible Advanced Color SDR displays. Has no effect while HDR is active.")});
    section("Performance");
    bool budget = s.gpuBudget > 0;
    form("performance", {toggle("Pause when covered", s.pause, "Pause rendering when other windows completely cover the desktop's usable area."), toggle("Limit wallpaper GPU time", budget, "Reduce this wallpaper's frame rate to stay within a GPU execution-time budget where possible.")});
    if (budget != (s.gpuBudget > 0)) s.gpuBudget = budget ? 50 : 0;
    if (budget) form("budget", {range("GPU time (ms/s)", s.gpuBudget, 1, 1000, 1, "%.0f", "Target GPU execution time per second for this wallpaper.")});
    const bool limited = s.gpuBudget > 0 || sharedBudget > 0;
    form("adaptive", {enabled_field(toggle("Adaptive resolution", s.adaptiveResolution, "Automatically reduce render resolution when necessary to meet the GPU time budget. Supported by animated single-pass shaders."), limited && !graph, graph ? "Adaptive resolution is not supported by this wallpaper." : "Enable a wallpaper or shared GPU time limit to use adaptive resolution.")});
}
}

#pragma once
// Platform-free shared application view: settings fields are declared once,
// consumed by both the Windows editor and the portable real-ImGui test harness.
#include "ui_imgui.h"
namespace swui {
inline Field hdr_output(bool& packed) {
    return {"HDR output format", [&packed](float w) {ImGui::SetNextItemWidth(w);int choice=packed?0:1;if(ImGui::Combo("##value",&choice,"Packed PQ (10-bit)\0FP16 scRGB\0"))packed=choice==0; }, "Packed PQ uses less backbuffer memory. FP16 scRGB uses a higher-precision linear format."};
}
inline void display_controls(swsettings::Settings& s) {
    form("display", {range("Frame rate (FPS)", s.fps, 1, 60, 1, "%.1f", "Maximum number of frames the wallpaper renders per second. Lower values reduce resource consumption."), range("Render scale (%)", s.scale, .1, 1, 100, "%.0f", "Render at a percentage of the display's resolution and upscale the result. At 50%, the shader renders one quarter as many pixels."), toggle("Allow HDR", s.hdr, "Allow HDR wallpapers to render in HDR when Windows HDR is enabled. Otherwise, use SDR output."), hdr_output(s.packedHDR), toggle("Cursor interaction", s.cursorInput, "Allow compatible shaders to receive the pointer position and mouse button state on this display."), toggle("High-precision SDR", s.highPrecisionSDR, "Use a higher-precision output format on compatible Advanced Color SDR displays. Has no effect while HDR is active.")});
    section("Performance");
    bool budget = s.gpuBudget > 0;
    form("performance", {toggle("Pause when covered", s.pause, "Pause rendering when other windows completely cover the desktop's usable area."), toggle("Recover automatically", s.recovery, "Attempt to restore wallpaper rendering automatically after attachment or rendering failures."), toggle("Limit wallpaper GPU time", budget, "Reduce this wallpaper's frame rate to stay within a GPU execution-time budget where possible."), toggle("Adaptive resolution", s.adaptiveResolution, "Automatically reduce render resolution when necessary to meet the GPU time budget. Supported by animated single-pass shaders.")});
    if (budget != (s.gpuBudget > 0)) s.gpuBudget = budget ? 50 : 0;
    if (budget) form("budget", {range("GPU time (ms/s)", s.gpuBudget, 1, 1000, 1, "%.0f", "Target GPU execution time per second for this wallpaper.")});
}
}

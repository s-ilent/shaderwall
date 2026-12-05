#pragma once
// Platform-free shared application view: settings fields are declared once,
// consumed by both the Windows editor and the portable real-ImGui test harness.
#include "ui_imgui.h"
namespace swui {
inline Field hdr_output(bool& packed) {
    return {"HDR output format", [&packed](float w) {ImGui::SetNextItemWidth(w);int choice=packed?0:1;if(ImGui::Combo("##value",&choice,"Packed PQ (10-bit)\0FP16 scRGB\0"))packed=choice==0; }, "Packed PQ saves backbuffer memory. Unsupported HDR presentation falls back to FP16 scRGB."};
}
inline void display_controls(swsettings::Settings& s) {
    form("display", {range("Frame rate (FPS)", s.fps, 1, 60, 1, "%.1f"), range("Render scale (%)", s.scale, .1, 1, 100, "%.0f"), toggle("Allow HDR", s.hdr, "Use HDR when Windows HDR is active; otherwise use SDR."), hdr_output(s.packedHDR), toggle("Cursor interaction", s.cursorInput, "Allow shaders declaring cursor input to read the pointer position and mouse buttons on this monitor. Off by default."), toggle("High-precision SDR", s.highPrecisionSDR, "Use FP16 linear on Advanced Color SDR/WCG displays, otherwise packed 10-bit. Ignored while HDR is active.")}, 132);
    section("Performance");
    bool budget = s.gpuBudget > 0;
    form("performance", {toggle("Pause when covered", s.pause), toggle("Recover attachment", s.recovery), toggle("GPU budget", budget, "Limit measured shader execution time, not GPU utilisation."), toggle("Adaptive resolution", s.adaptiveResolution, "Requires an active GPU budget. Animated single-pass shaders only.")}, 132);
    if (budget != (s.gpuBudget > 0)) s.gpuBudget = budget ? 50 : 0;
    if (budget) form("budget", {range("GPU time (ms/s)", s.gpuBudget, 1, 1000)}, 132);
}
}

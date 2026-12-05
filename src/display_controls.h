#pragma once
// Platform-free shared application view: settings fields are declared once,
// consumed by both the Windows editor and the portable real-ImGui test harness.
#include "ui_imgui.h"
namespace swui {
inline void display_controls(swsettings::Settings& s) {
    form("display", {range("Frame rate (FPS)", s.fps, 1, 60, 1, "%.1f"), range("Render scale (%)", s.scale, .1, 1, 100, "%.0f"), toggle("HDR output", s.hdr, "FP16 presentation; Windows HDR must be active. Shader colour is inferred from source."), toggle("10-bit SDR", s.highPrecisionSDR, "Packed 10-bit SDR presentation. No HDR or extra render passes; ignored when HDR output is enabled.")}, 132);
    section("Performance");
    bool budget = s.gpuBudget > 0;
    form("performance", {toggle("Pause when covered", s.pause), toggle("Recover attachment", s.recovery), toggle("GPU budget", budget, "Limit measured shader execution time, not GPU utilisation."), toggle("Adaptive resolution", s.adaptiveResolution, "Requires an active GPU budget. Animated single-pass shaders only.")}, 132);
    if (budget != (s.gpuBudget > 0)) s.gpuBudget = budget ? 50 : 0;
    if (budget) form("budget", {range("GPU time (ms/s)", s.gpuBudget, 1, 1000)}, 132);
}
}

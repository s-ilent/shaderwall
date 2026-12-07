#pragma once
// Platform-free shared application view: settings fields are declared once,
// consumed by both the Windows editor and the portable real-ImGui test harness.
//
// The wording belongs to the host. Every member of ControlText is optional and
// defaults to the English text below, so a host that does not localise needs no
// change, and this layer stays independent of any translation runtime.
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
// Labels carry the identity as well as the text, so a host can translate them
// without changing which widget ImGui believes it is drawing.
struct ControlText {
    Label frameRate{"Frame rate (FPS)", "display.frame-rate"};
    Label renderScale{"Render scale (%)", "display.render-scale"};
    Label brightness{"Wallpaper brightness (EV)", "display.brightness"};
    Label allowHdr{"Allow HDR", "display.allow-hdr"};
    Label hdrFormat{"HDR output format", "display.hdr-format"};
    Label cursor{"Cursor interaction", "display.cursor"};
    Label highPrecision{"High-precision SDR", "display.high-precision"};
    Label pauseCovered{"Pause when covered", "display.pause-covered"};
    Label limitGpu{"Limit wallpaper GPU time", "display.limit-gpu"};
    Label gpuBudget{"GPU time (ms/s)", "display.gpu-budget"};
    Label adaptive{"Adaptive resolution", "display.adaptive"};
    Label restoreDefault{"Restore default", "display.restore-default"};
    const char* performance = "Performance";
    const char* packedPq = "Packed PQ (10-bit)";
    const char* fp16Scrgb = "FP16 scRGB";
};
inline const ControlText& default_control_text() {
    static const ControlText text;
    return text;
}
// ImGui wants a label that carries its own id when the text can be translated.
inline std::string identified(const Label& label) {
    if (!label.id || !*label.id || std::string_view(label.text) == label.id) return label.text;
    return std::string(label.text) + "###" + label.id;
}
inline Field frame_rate(double& fps, double refreshHz = swrefresh::fallbackHz, const ControlText& text = default_control_text()) { return range(text.frameRate, fps, 1, swrefresh::sanitize(refreshHz), 1, "%.2f", "Maximum wallpaper frame rate, limited by the display's refresh rate. Lower values reduce resource consumption."); }
inline Field render_scale(double& value, const ControlText& text = default_control_text()) { return range(text.renderScale, value, .1, 1, 100, "%.0f", "Render at a percentage of the display's resolution and upscale the result. At 50%, the shader renders one quarter as many pixels."); }
inline Field wallpaper_brightness(double& value, const ControlText& text = default_control_text()) {
    return {text.brightness, [&value, &text](float w) {
                numeric_pair(w, ImGuiDataType_Double, value, swexposure::minimumEV, swexposure::maximumEV, "%.2f");
                if (ImGui::BeginPopupContextItem("##exposure-reset")) {
                    const std::string reset = identified(text.restoreDefault);
                    if (ImGui::MenuItem(reset.c_str(), nullptr, false, value != 0)) value = 0;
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
inline Field allow_hdr(bool& hdr, const ControlText& text = default_control_text()) { return toggle(text.allowHdr, hdr, "Allow HDR wallpapers to render in HDR when Windows HDR is enabled. Otherwise, use SDR output."); }
inline Field hdr_output(bool& packed, bool enabled = true, const ControlText& text = default_control_text()) {
    return enabled_field({text.hdrFormat, [&packed, &text](float w) {
                              ImGui::SetNextItemWidth(w);
                              int choice = packed ? 0 : 1;
                              std::string items;
                              items.append(text.packedPq);
                              items.push_back('\0');
                              items.append(text.fp16Scrgb);
                              items.push_back('\0');
                              if (ImGui::Combo("##value", &choice, items.c_str())) packed = choice == 0;
                          },
                             "Packed PQ uses less backbuffer memory. FP16 scRGB uses a higher-precision linear format."},
        enabled, "Enable Allow HDR to change this setting.");
}
inline void display_controls(swsettings::Settings& s, double sharedBudget = 0, bool graph = false, bool cursorKnown = false, bool usesCursor = false, bool supportsExposure = true, double refreshHz = swrefresh::fallbackHz, const ControlText& text = default_control_text()) {
    form("display", {frame_rate(s.fps, refreshHz, text), render_scale(s.scale, text), enabled_field(wallpaper_brightness(s.exposureEV, text), supportsExposure, "This compiled shader does not support wallpaper exposure. Recompile or reimport its source."), allow_hdr(s.hdr, text)});
    form("output", {hdr_output(s.packedHDR, s.hdr, text), toggle(text.cursor, s.cursorInput, cursorKnown && !usesCursor ? "The selected shader does not support cursor input." : "Allow compatible shaders to receive the pointer position and mouse button state on this display."), toggle(text.highPrecision, s.highPrecisionSDR, "Use a higher-precision output format on compatible Advanced Color SDR displays. Has no effect while HDR is active.")});
    section(text.performance);
    bool budget = s.gpuBudget > 0;
    form("performance", {toggle(text.pauseCovered, s.pause, "Pause rendering when other windows completely cover the desktop's usable area."), toggle(text.limitGpu, budget, "Reduce this wallpaper's frame rate to stay within a GPU execution-time budget where possible.")});
    if (budget != (s.gpuBudget > 0)) s.gpuBudget = budget ? 50 : 0;
    if (budget) form("budget", {range(text.gpuBudget, s.gpuBudget, 1, 1000, 1, "%.0f", "Target GPU execution time per second for this wallpaper.")});
    const bool limited = s.gpuBudget > 0 || sharedBudget > 0;
    form("adaptive", {enabled_field(toggle(text.adaptive, s.adaptiveResolution, "Automatically reduce render resolution when necessary to meet the GPU time budget. Supported by animated single-pass shaders."), limited && !graph, graph ? "Adaptive resolution is not supported by this wallpaper." : "Enable a wallpaper or shared GPU time limit to use adaptive resolution.")});
}
}

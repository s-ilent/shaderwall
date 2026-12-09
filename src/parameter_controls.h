#pragma once
#include "language_model.h"
#include "parameter_profile.h"
#include "ui/ui_imgui.h"
namespace swui {
inline bool parameter_controls(const swparam::Schema& schema, swparam::Overrides& values, const swlang::Localisation& loc) {
    if (schema.parameters.empty() && values.empty()) return false;
    section(loc.tri("parameters.heading", "Shader parameters").c_str());
    bool changed = false;
    try {
        (void)swparam::pack_overrides(schema, values);
    } catch (const std::exception& e) {
        caption(loc.tri("parameters.incompatible", "Saved parameters are incompatible with this shader.").c_str());
        help_tip(e.what());
        const bool reset = ImGui::Button(loc.tri("parameters.restore-all", "Restore defaults").c_str());
        help_tip(loc.tri("parameters.restore-all.help", "Restore the original values of all parameters for this wallpaper.").c_str());
        if (reset) {
            values.clear();
            return true;
        }
        return false;
    }
    if (!schema.presets.empty()) {
        // Literal text and stable IDs: a name containing ## is still a name.
        const auto matches = [&](const swparam::Preset& preset) {
            for (const auto& p : schema.parameters)
                if (swparam::current_value(p, values) != swparam::current_value(p, preset.values)) return false;
            return true;
        };
        ImGui::PushID("shader-presets");
        caption(loc.tri("parameters.presets", "Presets").c_str());
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        float previousRight = 0;
        for (size_t i = 0; i < schema.presets.size(); ++i) {
            const auto& preset = schema.presets[i];
            const auto& style = ImGui::GetStyle();
            const float width = ImGui::CalcTextSize(preset.label.c_str(), nullptr, false).x + 2 * style.FramePadding.x;
            if (i > 0 && previousRight + style.ItemSpacing.x + width <= right) ImGui::SameLine();
            ImGui::PushID(static_cast<int>(i));
            const bool selected = matches(preset);
            if (selected) ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonActive]);
            if (ImGui::Button("##preset", ImVec2(std::max(1.f, std::min(width, ImGui::GetContentRegionAvail().x)), 0))) {
                if (!selected) {
                    values = preset.values;
                    changed = true;
                }
            }
            if (selected) ImGui::PopStyleColor();
            const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
            previousRight = hi.x;
            auto* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(lo, hi, true);
            dl->AddText(ImVec2(lo.x + style.FramePadding.x, lo.y + style.FramePadding.y), ImGui::GetColorU32(ImGuiCol_Text), preset.label.c_str());
            dl->PopClipRect();
            if (width > hi.x - lo.x) help_tip(preset.label.c_str());
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    for (const auto& p : schema.parameters) {
        auto value = swparam::current_value(p, values);
        ImGui::PushID(p.key.c_str());
        bool edited = false;
        // Display literal label text separately; user labels are not ImGui IDs.
        form("parameter", {{p.label.c_str(), [&](float w) {
                                ImGui::SetNextItemWidth(w);
                                switch (p.kind) {
                                case swparam::Kind::Float: {
                                    auto& v = std::get<float>(value);
                                    const auto lo = std::get<float>(p.minimum), hi = std::get<float>(p.maximum);
                                    if (lo < hi && lo > -1e30f && hi < 1e30f)
                                        edited = numeric_pair(w, ImGuiDataType_Float, v, lo, hi, "%.5g");
                                    else {
                                        edited = ImGui::InputFloat("##value", &v, 0, 0, "%.9g");
                                        if (edited && std::isfinite(v)) v = std::clamp(v, lo, hi);
                                    }
                                    break;
                                }
                                case swparam::Kind::Int: {
                                    // InputScalar + clamping works over the entire int32 range; ImGui sliders do not.
                                    auto& v = std::get<int32_t>(value);
                                    edited = ImGui::InputScalar("##value", ImGuiDataType_S32, &v);
                                    if (edited) v = std::clamp(v, std::get<int32_t>(p.minimum), std::get<int32_t>(p.maximum));
                                    break;
                                }
                                case swparam::Kind::Bool: edited = ImGui::Checkbox("##value", &std::get<bool>(value)); break;
                                case swparam::Kind::Enum: {
                                    // Resolve any stored form to an index for display,
                                    // and save the label so reordering keeps meaning.
                                    int32_t v = 0;
                                    if (!swparam::numeric(p, value, v)) v = 0;
                                    v = std::clamp(v, std::get<int32_t>(p.minimum), std::get<int32_t>(p.maximum));
                                    if (ImGui::BeginCombo("##value", p.options.at(static_cast<size_t>(v)).c_str())) {
                                        for (size_t i = 0; i < p.options.size(); ++i) {
                                            ImGui::PushID(static_cast<int>(i));
                                            const ImVec2 pos = ImGui::GetCursorScreenPos();
                                            if (ImGui::Selectable("##option", v == static_cast<int32_t>(i), 0, ImVec2(0, ImGui::GetTextLineHeight()))) {
                                                value = p.options[i];
                                                edited = true;
                                            }
                                            ImGui::GetWindowDrawList()->AddText(pos, ImGui::GetColorU32(ImGuiCol_Text), p.options[i].c_str());
                                            ImGui::PopID();
                                        }
                                        ImGui::EndCombo();
                                    }
                                    break;
                                }
                                case swparam::Kind::Color: edited = ImGui::ColorEdit3("##value", std::get<swparam::Color>(value).data(), ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_InputRGB); break;
                                }
                                if (ImGui::BeginPopupContextItem("##parameter-reset")) {
                                    if (ImGui::MenuItem(loc.tri("parameters.restore", "Restore default").c_str(), nullptr, false, !swparam::equals_default(p, value))) {
                                        value = p.initial;
                                        edited = true;
                                    }
                                    help_tip(loc.tri("parameters.restore.help", "Restore this parameter's original value.").c_str());
                                    ImGui::EndPopup();
                                }
                            }}});
        if (edited && swparam::valid(p, value)) {
            swparam::edit_override(values, p, value);
            changed = true;
        }
        ImGui::PopID();
    }
    if (!values.empty()) {
        const bool reset = ImGui::Button(loc.tri("parameters.restore-all", "Restore defaults").c_str());
        help_tip(loc.tri("parameters.restore-all.help", "Restore the original values of all parameters for this wallpaper.").c_str());
        if (reset) {
            values.clear();
            changed = true;
        }
    }
    return changed;
}
}

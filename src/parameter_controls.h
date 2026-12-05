#pragma once
#include "parameter_profile.h"
#include "ui_imgui.h"
namespace swui {
inline bool parameter_controls(const swparam::Schema& schema, swparam::Overrides& values) {
    if (schema.parameters.empty() && values.empty()) return false;
    section("Shader parameters");
    bool changed = false;
    try {
        (void)swparam::pack_overrides(schema, values);
    } catch (const std::exception& e) {
        caption(e.what());
        if (ImGui::Button("Reset incompatible parameters")) {
            values.clear();
            return true;
        }
        return false;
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
                                        edited = ImGui::SliderFloat("##value", &v, lo, hi, "%.5g", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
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
                                    auto& v = std::get<int32_t>(value);
                                    if (ImGui::BeginCombo("##value", p.options.at(static_cast<size_t>(v)).c_str())) {
                                        for (size_t i = 0; i < p.options.size(); ++i) {
                                            ImGui::PushID(static_cast<int>(i));
                                            const ImVec2 pos = ImGui::GetCursorScreenPos();
                                            if (ImGui::Selectable("##option", v == static_cast<int32_t>(i), 0, ImVec2(0, ImGui::GetTextLineHeight()))) {
                                                v = static_cast<int32_t>(i);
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
                            }}},
            132);
        if (edited && swparam::valid(p, value)) {
            swparam::edit_override(values, p, value);
            changed = true;
        }
        ImGui::PopID();
    }
    if (!values.empty() && ImGui::Button("Reset shader parameters")) {
        values.clear();
        changed = true;
    }
    return changed;
}
}

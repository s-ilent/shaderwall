#pragma once
#include "parameter_selection.h"
#include "ui/ui_imgui.h"
namespace swui {
// Draw one assignment's parameters. The preset buttons are selected by the
// assignment's own choice rather than by comparing packed values: a local edit
// can make two presets look identical, and an explicit default makes a preset
// look like no preset at all. Everything the widget changes goes through the
// shared model in parameter_selection.h.
inline bool parameter_controls(const swparam::Schema& schema, ParameterSelection& selection, const swparam::Overrides* base = nullptr) {
    if (schema.parameters.empty() && selection.local.empty()) return false;
    section("Shader parameters");
    bool changed = false;
    swparam::Overrides preview;
    try {
        preview = base ? swparam::apply_preset(schema, *base, {"Local overrides", selection.local}, true) : resolved(schema, selection);
        (void)swparam::pack_overrides(schema, preview);
    } catch (const std::exception& e) {
        caption("Saved parameters are incompatible with this shader.");
        help_tip(e.what());
        const bool reset = ImGui::Button("Restore defaults");
        help_tip("Restore the original values of all parameters for this wallpaper.");
        if (reset) {
            reset_local(selection);
            selection.preset.clear();
            return true;
        }
        return false;
    }
    const auto* selectedBase = base_preset(schema, selection);
    if (!base && !schema.presets.empty()) {
        // Literal text and stable IDs: a name containing ## is still a name.
        ImGui::PushID("shader-presets");
        caption("Presets");
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        float previousRight = 0;
        for (size_t i = 0; i < schema.presets.size(); ++i) {
            const auto& preset = schema.presets[i];
            const auto& style = ImGui::GetStyle();
            const float width = ImGui::CalcTextSize(preset.label.c_str(), nullptr, false).x + 2 * style.FramePadding.x;
            if (i > 0 && previousRight + style.ItemSpacing.x + width <= right) ImGui::SameLine();
            ImGui::PushID(static_cast<int>(i));
            const bool selected = selectedBase == &preset;
            if (selected) ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonActive]);
            if (ImGui::Button("##preset", ImVec2(std::max(1.f, std::min(width, ImGui::GetContentRegionAvail().x)), 0))) {
                choose_preset(schema, selection, preset.label);
                changed = true;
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
        auto value = swparam::current_value(p, preview);
        const bool local = is_local(selection, p.key);
        ImGui::PushID(p.key.c_str());
        bool edited = false, restore = false;
        // A locally edited parameter is marked so the override is visible, and its
        // context menu returns it to whatever the preset declares.
        const std::string captionText = local ? std::string(p.label) + " *" : p.label;
        form("parameter", {{captionText.c_str(), [&](float w) {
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
                                    if (ImGui::MenuItem("Restore default", nullptr, false, local)) restore = true;
                                    help_tip("Return this parameter to the value its preset declares.");
                                    ImGui::EndPopup();
                                }
                            }}});
        // An explicit local assignment is recorded even when the new value equals
        // the authored default; that equality is what the old model could not say.
        if (edited && !restore && swparam::valid(p, value)) {
            edit_local(p, selection, value);
            changed = true;
        }
        if (restore) {
            reset_local(selection, p.key);
            changed = true;
        }
        ImGui::PopID();
    }
    if (has_local(selection)) {
        const bool reset = ImGui::Button("Clear local edits");
        help_tip("Return every parameter to the value its preset declares.");
        if (reset) {
            reset_local(selection);
            changed = true;
        }
    }
    return changed;
}

// Convenience for callers that still hold a bare override set: the incoming
// values are local edits, and the returned set is the flattened appearance.
inline bool parameter_controls(const swparam::Schema& schema, swparam::Overrides& values) {
    auto selection = import_selection(schema, values);
    if (!parameter_controls(schema, selection)) return false;
    values = flatten(schema, selection);
    return true;
}
}

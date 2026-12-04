#pragma once
// Only included by settings_editor.cpp, with ImGui context current.
#include "theme_model.h"
#include "imgui.h"
namespace swtheme {
// Set by the editor once the system Semibold face is loaded.
inline ImFont* semiboldFont=nullptr;
inline ImVec4 color(RGB c){return ImVec4(float(component(c,16))/255.f,float(component(c,8))/255.f,float(component(c,0))/255.f,1);}
inline void apply(const Preferences& prefs,bool light,float dpi){auto p=palette(prefs,light);auto& st=ImGui::GetStyle();st=ImGuiStyle();if(luminance(p.background)>.5)ImGui::StyleColorsLight();else ImGui::StyleColorsDark();
    st.WindowRounding=0;st.WindowBorderSize=0;st.ChildRounding=8;st.ChildBorderSize=0;st.FrameRounding=7;st.FrameBorderSize=0;st.PopupRounding=8;st.PopupBorderSize=1;st.GrabRounding=6;st.ScrollbarRounding=8;
    st.WindowPadding=ImVec2(16,14);st.FramePadding=prefs.compact?ImVec2(8,4):ImVec2(10,6);st.ItemSpacing=prefs.compact?ImVec2(8,6):ImVec2(10,9);st.ItemInnerSpacing=ImVec2(7,5);st.ScrollbarSize=8;st.GrabMinSize=12;st.SeparatorTextBorderSize=0;st.SeparatorTextPadding=ImVec2(0,6);
    auto& c=st.Colors;auto hover=readable_tint(p.control,p.accent,p.text,.13),active=readable_tint(p.control,p.accent,p.text,.25);auto selected=readable_tint(p.surface,p.accent,p.text,.18);
    c[ImGuiCol_Text]=color(p.text);c[ImGuiCol_TextDisabled]=color(p.muted);c[ImGuiCol_WindowBg]=color(p.background);c[ImGuiCol_ChildBg]=color(p.background);c[ImGuiCol_PopupBg]=color(p.surface);c[ImGuiCol_Border]=color(p.border);c[ImGuiCol_BorderShadow]=ImVec4(0,0,0,0);
    c[ImGuiCol_FrameBg]=c[ImGuiCol_Button]=color(p.control);c[ImGuiCol_FrameBgHovered]=c[ImGuiCol_ButtonHovered]=color(hover);c[ImGuiCol_FrameBgActive]=c[ImGuiCol_ButtonActive]=color(active);
    c[ImGuiCol_TitleBg]=c[ImGuiCol_TitleBgCollapsed]=color(p.background);c[ImGuiCol_TitleBgActive]=c[ImGuiCol_MenuBarBg]=color(p.surface);
    c[ImGuiCol_Header]=color(selected);c[ImGuiCol_HeaderHovered]=color(hover);c[ImGuiCol_HeaderActive]=color(active);c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=c[ImGuiCol_SliderGrabActive]=color(p.accent);
    c[ImGuiCol_Separator]=color(p.border);c[ImGuiCol_SeparatorHovered]=c[ImGuiCol_SeparatorActive]=color(p.accent);c[ImGuiCol_ScrollbarBg]=ImVec4(0,0,0,0);c[ImGuiCol_ScrollbarGrab]=color(p.border);c[ImGuiCol_ScrollbarGrabHovered]=color(hover);c[ImGuiCol_ScrollbarGrabActive]=color(active);c[ImGuiCol_ResizeGrip]=color(p.border);c[ImGuiCol_ResizeGripHovered]=c[ImGuiCol_ResizeGripActive]=color(p.accent);
    c[ImGuiCol_TextSelectedBg]=color(selected);c[ImGuiCol_TextLink]=color(p.accent);c[ImGuiCol_DragDropTarget]=color(p.accent);c[ImGuiCol_UnsavedMarker]=color(p.warning);c[ImGuiCol_NavCursor]=color(p.accent);c[ImGuiCol_PlotLines]=c[ImGuiCol_PlotHistogram]=color(p.accent);c[ImGuiCol_PlotLinesHovered]=c[ImGuiCol_PlotHistogramHovered]=color(p.warning);
    c[ImGuiCol_TableHeaderBg]=color(p.control);c[ImGuiCol_TableBorderStrong]=c[ImGuiCol_TableBorderLight]=color(p.border);c[ImGuiCol_TableRowBgAlt]=color(blend(p.surface,p.control,.4));
    st.ScaleAllSizes(dpi*static_cast<float>(prefs.scale));st.FontSizeBase=16;st.FontScaleDpi=dpi;st.FontScaleMain=static_cast<float>(prefs.scale);
}
// Use ImGui's normal button item for keyboard focus, ID, activation and disabled state.
// Standard navigable ImGui item with a custom-painted switch; no internal API or animation timer.
inline bool toggle(const char* label,bool* value,const Palette& p){const auto& style=ImGui::GetStyle();float h=ImGui::GetFrameHeight(),trackH=h*.68f,trackW=trackH*1.8f,gap=style.ItemInnerSpacing.x;
    float wrap=std::max(1.f,ImGui::GetContentRegionAvail().x-trackW-gap);auto text=ImGui::CalcTextSize(label,nullptr,false,wrap);auto origin=ImGui::GetCursorScreenPos();float height=std::max(h,text.y+style.FramePadding.y*2);
    bool pressed=ImGui::InvisibleButton(label,ImVec2(trackW+gap+text.x,height),ImGuiButtonFlags_EnableNav);if(pressed)*value=!*value;if(!ImGui::IsItemVisible())return pressed;
    auto* dl=ImGui::GetWindowDrawList();float y=origin.y+(h-trackH)*.5f,r=trackH*.5f;RGB fill=*value?p.accent:(ImGui::IsItemHovered()?blend(p.control,p.accent,.2):p.control);
    auto a=ImVec2(origin.x,y),b=ImVec2(origin.x+trackW,y+trackH);dl->AddRectFilled(a,b,ImGui::GetColorU32(color(fill)),r);if(!*value)dl->AddRect(a,b,ImGui::GetColorU32(color(p.border)),r);
    dl->AddCircleFilled(ImVec2(*value?b.x-r:a.x+r,y+r),r*.76f,ImGui::GetColorU32(color(*value?ink(fill):p.text)));
    dl->AddText(ImGui::GetFont(),ImGui::GetFontSize(),ImVec2(b.x+gap,origin.y+style.FramePadding.y),ImGui::GetColorU32(ImGuiCol_Text),label,nullptr,wrap);
    return pressed;
}
inline bool labeled_slider(const char* label,float* value,float low,float high,const char* format){
    ImGui::PushID(label);ImGui::TextUnformatted(label);ImGui::SetNextItemWidth(-1);const bool changed=ImGui::SliderFloat("##value",value,low,high,format);ImGui::PopID();return changed;
}
inline bool primary(const char* label,const Palette& p){ImGui::PushStyleColor(ImGuiCol_Button,color(p.accent));auto text=ink(p.accent);auto toward=text==0?0xffffffu:0u;ImGui::PushStyleColor(ImGuiCol_ButtonHovered,color(blend(p.accent,toward,.10)));ImGui::PushStyleColor(ImGuiCol_ButtonActive,color(blend(p.accent,toward,.20)));ImGui::PushStyleColor(ImGuiCol_Text,color(ink(p.accent)));bool pressed=ImGui::Button(label);ImGui::PopStyleColor(4);return pressed;}
}

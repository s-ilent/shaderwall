#pragma once
// ImGui card view; deliberately uses public API only. Caller owns frame cache.
#include "gallery_model.h"
#include "theme_imgui.h"
namespace swgallery {
using Thumb=Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
using ThumbnailCache=Cache<Thumb>;
inline const Thumb* thumbnail(ThumbnailCache& cache,ID3D11Device* device,const swlibrary::fs::path& key){return cache.get(key,[&](const auto& path){try{return swlibrary::load_thumbnail(device,path);}catch(const std::exception&){return Thumb{};}});}
inline ImTextureID texture_id(const Thumb& value){return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(value.Get()));}
inline bool card(const swlibrary::Entry& e,size_t index,bool selected,float width,float height,float imageHeight,const swtheme::Palette& palette,ThumbnailCache& cache,ID3D11Device* device){
    ImGui::PushID(static_cast<int>(index));const auto a=ImGui::GetCursorScreenPos();const ImVec2 b(a.x+width,a.y+height);
    bool pressed=ImGui::InvisibleButton("##wallpaper",ImVec2(width,height),ImGuiButtonFlags_EnableNav);
    if(ImGui::IsItemVisible()){
        auto* dl=ImGui::GetWindowDrawList();const float font=ImGui::GetFontSize(),pad=std::min(6.f*font/16.f,width*.1f),round=ImGui::GetStyle().FrameRounding;
        const auto tint=[&](swtheme::RGB c){return ImGui::GetColorU32(swtheme::color(c));};
        dl->AddRectFilled(a,b,tint(selected||ImGui::IsItemHovered()?palette.control:palette.surface),round);
        ImVec2 lo(a.x+pad,a.y+pad),hi(b.x-pad,a.y+pad+imageHeight);
        dl->AddRectFilled(lo,hi,tint(palette.background),round);
        auto* tex=thumbnail(cache,device,e.folder);
        if(tex&&*tex)dl->AddImageRounded(texture_id(*tex),lo,hi,ImVec2(0,0),ImVec2(1,1),IM_COL32_WHITE,round);
        else{const char* label=tex?"No thumbnail":"Loading...";auto extent=ImGui::CalcTextSize(label);dl->PushClipRect(lo,hi,true);dl->AddText(ImVec2(std::max(lo.x,lo.x+(hi.x-lo.x-extent.x)*.5f),lo.y+(hi.y-lo.y-extent.y)*.5f),tint(palette.muted),label);dl->PopClipRect();}
        dl->PushClipRect(ImVec2(lo.x,hi.y),ImVec2(hi.x,b.y),true);
        dl->AddText(ImVec2(lo.x,hi.y+pad),tint(palette.text),e.title.c_str());
        const auto meta=std::string(e.hdr?"HDR":"SDR")+"  |  "+swlibrary::extension(e.payload);
        dl->AddText(ImVec2(lo.x,hi.y+pad+font+2),tint(palette.muted),meta.c_str());dl->PopClipRect();
        dl->AddRect(a,b,tint(selected?palette.accent:palette.border),round,0,selected?2.f:1.f);
        if(ImGui::IsItemHovered()||ImGui::IsItemFocused()){ImGui::BeginTooltip();ImGui::TextUnformatted(e.title.c_str());ImGui::TextDisabled("%s",meta.c_str());ImGui::EndTooltip();}
    }
    ImGui::PopID();return pressed;
}
// Return a selected original entry index, not a filtered position.
inline int grid(const std::vector<swlibrary::Entry>& entries,const std::vector<size_t>& indices,int selected,ThumbnailCache& cache,ID3D11Device* device,const swtheme::Palette& palette){
    const float font=ImGui::GetFontSize(),gap=ImGui::GetStyle().ItemSpacing.x;
    const auto l=layout(ImGui::GetContentRegionAvail().x,gap,175.f*font/16.f);
    const float pad=std::min(6.f*font/16.f,l.width*.1f),imageHeight=(l.width-pad*2)*9.f/16.f;
    const float height=imageHeight+pad*3+font*2+6;
    ImGuiListClipper clip;clip.Begin(static_cast<int>(rows(indices.size(),l.columns)),height+ImGui::GetStyle().ItemSpacing.y);
    int result=selected;
    while(clip.Step())for(int row=clip.DisplayStart;row<clip.DisplayEnd;++row){for(size_t col=0;col<l.columns;++col){size_t pos=static_cast<size_t>(row)*l.columns+col;if(pos>=indices.size())break;auto i=indices[pos];if(col)ImGui::SameLine(0,gap);if(card(entries[i],i,result==static_cast<int>(i),l.width,height,imageHeight,palette,cache,device))result=static_cast<int>(i);}}
    return result;
}
}

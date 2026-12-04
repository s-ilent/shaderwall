#pragma once
#include "diagnostic_model.h"
#include "theme_imgui.h"
namespace swdiag {
inline ImU32 ink(swtheme::RGB c){return ImGui::ColorConvertFloat4ToU32(swtheme::color(c));}
// Actual monotonic sample times, not equally spaced vector indices. Missing data
// and collection gaps break polylines instead of pretending to be zero.
inline float x_for(uint64_t tick,uint64_t end,float x,float width){double age=end>=tick?double(end-tick):0.;return x+width*static_cast<float>(1.-std::min(1.,age/double(historyMs)));}
template<class F,class G> inline void plot(const char* title,const std::deque<Sample>& data,uint64_t end,F first,G second,double floor,const swtheme::Palette& c){
    ImGui::TextUnformatted(title);double high=floor;for(const auto& s:data){high=std::max(high,std::max(first(s.row),second(s.row)));}high*=1.1;
    const auto pos=ImGui::GetCursorScreenPos();const float width=std::max(1.f,ImGui::GetContentRegionAvail().x),height=std::max(50.f,ImGui::GetFontSize()*4.5f);
    ImGui::Dummy(ImVec2(width,height));auto* dl=ImGui::GetWindowDrawList();dl->AddRectFilled(pos,ImVec2(pos.x+width,pos.y+height),ink(c.background),3.f);
    for(unsigned i=1;i<4;++i){float y=pos.y+height*float(i)/4.f;dl->AddLine(ImVec2(pos.x,y),ImVec2(pos.x+width,y),ink(c.border));}
    auto line=[&](auto get,ImU32 col){bool have=false;uint64_t prev=0;ImVec2 pt{};for(const auto& s:data){const double v=get(s.row);if(v<0){have=false;continue;}ImVec2 at(x_for(s.tick,end,pos.x,width),pos.y+height*(1.f-static_cast<float>(std::clamp(v/high,0.,1.))));if(have&&contiguous(prev,s.tick))dl->AddLine(pt,at,col,1.6f);else dl->AddCircleFilled(at,2.f,col);pt=at;prev=s.tick;have=true;}};
    dl->PushClipRect(pos,ImVec2(pos.x+width,pos.y+height),true);line(second,ink(c.muted));line(first,ink(c.accent));dl->PopClipRect();dl->AddRect(pos,ImVec2(pos.x+width,pos.y+height),ink(c.border),3.f);
    ImGui::TextDisabled("120 s ago  |  vertical range 0 - %.3g  |  latest",high);
}
inline swtheme::RGB state_color(State s,const swtheme::Palette& c){switch(s){case State::Rendering:return c.success;case State::Static:return c.accent;case State::Disconnected:case State::Recovering:return c.error;default:return c.warning;}}
inline void timeline(const std::deque<Sample>& data,uint64_t end,const swtheme::Palette& c){ImGui::TextUnformatted("Output state (sampled)");auto pos=ImGui::GetCursorScreenPos();float w=std::max(1.f,ImGui::GetContentRegionAvail().x),h=ImGui::GetFontSize()*1.1f;ImGui::Dummy(ImVec2(w,h));auto* dl=ImGui::GetWindowDrawList();dl->AddRectFilled(pos,ImVec2(pos.x+w,pos.y+h),ink(c.background));for(size_t i=0;i<data.size();++i){auto& s=data[i];uint64_t until=i+1<data.size()&&contiguous(s.tick,data[i+1].tick)?data[i+1].tick:std::min(end,s.tick+1000);float x=x_for(s.tick,end,pos.x,w),right=x_for(until,end,pos.x,w);if(right>x)dl->AddRectFilled(ImVec2(x,pos.y),ImVec2(right,pos.y+h),ink(state_color(s.row.state,c)));else dl->AddLine(ImVec2(x,pos.y),ImVec2(x,pos.y+h),ink(state_color(s.row.state,c)));}if(ImGui::IsItemHovered()){double ratio=std::clamp(double(ImGui::GetMousePos().x-pos.x)/w,0.,1.);uint64_t age=static_cast<uint64_t>((1.-ratio)*historyMs);uint64_t tick=end>=age?end-age:0;for(auto it=data.rbegin();it!=data.rend();++it){if(it->tick<=tick&&tick-it->tick<=2500){ImGui::BeginTooltip();ImGui::TextUnformatted(state_name(it->row.state));if(it->reasons)ImGui::Text("Global:%s%s%s%s%s%s",it->reasons&1?" fullscreen":"",it->reasons&2?" application":"",it->reasons&4?" GPU workload":"",it->reasons&8?" GPU warmup":"",it->reasons&16?" screensaver":"",it->reasons&32?" Steam game":"");ImGui::EndTooltip();break;}}}ImGui::TextDisabled("Rendering / static / suspended / unavailable; empty = no sample");}
inline void graphs(const History& history,unsigned slot,uint64_t end,const swtheme::Palette& c){if(slot>=maxOutputs||history.series[slot].empty()){ImGui::TextDisabled("Waiting for samples...");return;}const auto& data=history.series[slot];const auto& r=data.back().row;
    ImGui::Text("%s | %.2f presents/s | target %.2f FPS",state_name(r.state),r.fps,r.target);
    plot("Presentation rate (FPS): measured / target",data,end,[](const Row& v){return v.fps;},[](const Row& v){return v.target;},1.,c);
    if(r.gpuSamples)ImGui::Text("GPU: %.4f ms mean, %.4f ms peak (%u completed samples)",r.gpuMean,r.gpuMax,r.gpuSamples);else ImGui::TextDisabled("GPU timing unavailable this interval");
    plot("GPU execution (ms): mean / peak",data,end,[](const Row& v){return v.gpuMean;},[](const Row& v){return v.gpuMax;},.01,c);
    if(r.intervalSamples)ImGui::Text("Submit interval: %.3f ms mean, %.3f ms peak (%u intervals)",r.intervalMean,r.intervalMax,r.intervalSamples);else ImGui::TextDisabled("Frame intervals unavailable this interval");
    plot("CPU draw-start interval (ms): mean / peak",data,end,[](const Row& v){return v.intervalMean;},[](const Row& v){return v.intervalMax;},1.,c);
    timeline(data,end,c);
}
}

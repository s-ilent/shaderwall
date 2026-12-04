#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>
namespace swperf {
inline std::vector<std::string> names(const std::string& text){
    std::vector<std::string> out;if(text.empty())return out;
    if(text.size()>4096)throw std::runtime_error("Pause application list exceeds 4096 bytes");
    for(std::size_t start=0;;){auto end=text.find(';',start);auto n=text.substr(start,end-start);
        if(n.size()<5||n.find_first_of("\\/:*?\"<>|\r\n\t")!=std::string::npos||n.front()==' '||n.back()==' ')throw std::runtime_error("Pause applications must be semicolon-separated executable basenames");
        auto ext=n.substr(n.size()-4);for(auto& c:ext)if(c>='A'&&c<='Z')c=char(c-'A'+'a');if(ext!=".exe"&&ext!=".scr")throw std::runtime_error("Pause application must end in .exe or .scr");
        out.push_back(n);if(out.size()>64)throw std::runtime_error("Too many pause applications");if(end==std::string::npos)break;start=end+1;
    }return out;
}
struct PauseLatch {
    unsigned state=0;std::chrono::steady_clock::time_point lastBlocked{};
    unsigned update(unsigned active,std::chrono::steady_clock::time_point now) noexcept {
        if(active){lastBlocked=now;state=active;}
        else if(state&&now-lastBlocked>=std::chrono::milliseconds(500))state=0;
        return state;
    }
};
// Budget is GPU timestamp milliseconds per wall-clock second, per output. This is
// not board utilization, a GPU priority reservation or an upper bound on a draw.
struct Budget {
    double ceiling=20, limit=0, rate=20, estimate=0;unsigned cheap=0;uint64_t minimumFrame=0,lastSample=0;bool sampled=false;
    void reset(double maxFps,double msPerSecond,uint64_t from=0) noexcept {ceiling=maxFps;limit=msPerSecond;rate=maxFps;estimate=0;cheap=0;minimumFrame=from;lastSample=0;sampled=false;}
    bool enabled()const noexcept{return limit>0;}
    bool observe(uint64_t frame,double ms) noexcept {
        if(!enabled()||frame<minimumFrame||(sampled&&frame<=lastSample)||!std::isfinite(ms)||ms<0)return false;
        sampled=true;lastSample=frame;
        // React to a costly sample immediately; decay the estimate slowly.
        estimate=std::max(ms,estimate*.875+ms*.125);
        double target=std::clamp(limit/std::max(estimate,.000001),.25,ceiling),old=rate;
        if(target<rate){rate=target;cheap=0;}
        else if(target>rate*1.15||(target==ceiling&&rate<ceiling)){if(++cheap>=8){rate=std::min(target,rate*1.10);cheap=0;}}
        else cheap=0;
        return rate!=old;
    }
    bool floor_limited()const noexcept{return sampled&&estimate*.25>limit;}
};
}

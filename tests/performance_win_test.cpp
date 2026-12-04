#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "performance_win.h"
#include <cassert>
int main(){using namespace swperf;
    RECT m{-3840,0,0,2160};assert(fullscreen_rect(m,m));assert(fullscreen_rect(RECT{-3842,0,0,2160},m));assert(!fullscreen_rect(RECT{-3840,0,0,2110},m));assert(!fullscreen_rect(RECT{0,0,3840,2160},m));
    wchar_t path[32768]{};DWORD size=GetModuleFileNameW(nullptr,path,32768);assert(size&&size<32768);auto name=std::filesystem::path(path).filename().wstring();bool matched=false;assert(scan({name},matched)&&matched);for(auto& ch:name)if(ch>=L'a'&&ch<=L'z')ch=wchar_t(ch-L'a'+L'A');assert(scan({name},matched)&&matched);assert(scan({L"ShaderWall-never-running-6eb79f5e.exe"},matched)&&!matched);assert(scan({},matched)&&!matched);
    bool busy=true;assert(external_work({{GetCurrentProcessId(),100.0}},busy)&&!busy);
    // Confirm the vendor-neutral counter actually yields valid 3D/compute instances.
    // A missing WDDM provider is explicitly reported as unverified, not measured idle.
    EngineQuery query;std::vector<EngineReading> samples;bool available=false;
    if(query.open()){for(int i=0;i<3&&!available;++i){Sleep(1000);available=query.read(samples);}}
    if(available){assert(!samples.empty());assert(external_work(samples,busy));std::cout<<"GPU engine counters available: "<<samples.size()<<" valid instances; competing work="<<busy<<'\n';}
    else {std::cerr<<"GPU engine counters unavailable: automatic workload detection NOT validated\n";return 1;}
    {GpuWatch watch;(void)watch.read();} // cancellation during initial warm-up
    std::cout<<"PASS: native geometry, process scan, self exclusion, PDH sampling and sampler shutdown (no visible windows)\n";
}

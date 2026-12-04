#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "performance_win.h"
#include <cassert>
int main(){using namespace swperf;
    RECT m{-3840,0,0,2160};assert(fullscreen_rect(m,m));assert(fullscreen_rect(RECT{-3842,0,0,2160},m));assert(!fullscreen_rect(RECT{-3840,0,0,2110},m));assert(!fullscreen_rect(RECT{0,0,3840,2160},m));
    wchar_t path[32768]{};DWORD size=GetModuleFileNameW(nullptr,path,32768);assert(size&&size<32768);auto name=std::filesystem::path(path).filename().wstring();bool matched=false;assert(scan({name},matched)&&matched);for(auto& ch:name)if(ch>=L'a'&&ch<=L'z')ch=wchar_t(ch-L'a'+L'A');assert(scan({name},matched)&&matched);assert(scan({L"ShaderWall-never-running-6eb79f5e.exe"},matched)&&!matched);assert(scan({},matched)&&!matched);
    std::cout<<"PASS: 8 native geometry and same-session process scan assertions (no visible windows)\n";
}

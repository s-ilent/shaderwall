#pragma once
// Profile-scoped, session-local snapshot. No polling worker, disk writes, or commands.
#include "editor_win.h"
#include <cstring>
#include <memory>
namespace swdiag {
constexpr size_t capacity=65536;
constexpr uint32_t magic=0x31445753; // SWD1
struct Snapshot {uint32_t version=0,size=0;uint64_t tick=0;char text[capacity]{};};
struct Handle {HANDLE value=nullptr;~Handle(){if(value)CloseHandle(value);}Handle()=default;Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;};
struct View {Snapshot* data=nullptr;~View(){if(data)UnmapViewOfFile(data);}View()=default;View(const View&)=delete;View& operator=(const View&)=delete;};
struct Lock {HANDLE h;bool held;explicit Lock(HANDLE m):h(m),held(false){if(h){auto r=WaitForSingleObject(h,0);held=r==WAIT_OBJECT_0||r==WAIT_ABANDONED;}}~Lock(){if(held)ReleaseMutex(h);}Lock(const Lock&)=delete;Lock& operator=(const Lock&)=delete;};
inline std::wstring name(const std::filesystem::path& p){return sweditor::event_name(p)+L".Diagnostics.v1";}
class Publisher {
    Handle mutex,map;View view;
public:
    explicit Publisher(const std::filesystem::path& p){auto n=name(p);mutex.value=CreateMutexW(nullptr,FALSE,(n+L".Lock").c_str());if(!mutex.value)return;map.value=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,static_cast<DWORD>(sizeof(Snapshot)),n.c_str());if(!map.value)return;view.data=static_cast<Snapshot*>(MapViewOfFile(map.value,FILE_MAP_WRITE,0,0,sizeof(Snapshot)));}
    void publish(const std::string& s){if(!view.data||s.size()>capacity)return;Lock l(mutex.value);if(!l.held)return;auto* d=view.data;d->version=0;d->size=static_cast<uint32_t>(s.size());std::memcpy(d->text,s.data(),s.size());d->tick=GetTickCount64();d->version=magic;}
};
inline std::optional<std::string> read(const std::filesystem::path& p){auto n=name(p);Handle mutex,map;mutex.value=OpenMutexW(SYNCHRONIZE|MUTEX_MODIFY_STATE,FALSE,(n+L".Lock").c_str());map.value=OpenFileMappingW(FILE_MAP_READ,FALSE,n.c_str());if(!mutex.value||!map.value)return {};View view;view.data=static_cast<Snapshot*>(MapViewOfFile(map.value,FILE_MAP_READ,0,0,sizeof(Snapshot)));if(!view.data)return {};Lock l(mutex.value);if(!l.held)return {};auto* d=view.data;auto now=GetTickCount64();if(d->version!=magic||d->size>capacity||d->tick>now||now-d->tick>5000)return {};return std::string(d->text,d->size);}
}

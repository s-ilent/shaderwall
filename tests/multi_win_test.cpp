// No shell mutation, no real tray icon, no registry writes, no visible windows.
#define wmain shaderwall_unused_entry
#include "main.cpp"
#undef wmain
#include <cassert>
int main(){
    using namespace swmulti_win;
    // Mutual exclusion is tested with a private named mutex rather than the live desktop lease.
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=instance;wc.lpszClassName=L"ShaderWallMultiHiddenTest";assert(RegisterClassW(&wc));
    auto a=CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP|WS_EX_NOACTIVATE,wc.lpszClassName,L"Private A",WS_POPUP,0,0,64,32,nullptr,nullptr,instance,nullptr);
    auto b=CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP|WS_EX_NOACTIVATE,wc.lpszClassName,L"Private B",WS_POPUP,0,0,32,16,nullptr,nullptr,instance,nullptr);assert(a&&b&&!IsWindowVisible(a)&&!IsWindowVisible(b));
    auto ds=monitors();assert(!ds.empty());GpuPool pool;auto gpu=pool.get(ds[0]);auto sameGpu=pool.get(ds[0]);assert(gpu.get()==sameGpu.get());
    {Renderer first(a,64,32,64,32,false,false,gpu);Renderer second(b,32,16,32,16,false,true,sameGpu);
     assert(first.dev.Get()==second.dev.Get()&&first.ctx.Get()==second.ctx.Get()&&first.vs.Get()==second.vs.Get());assert(first.swap.Get()!=second.swap.Get()&&first.rt.Get()!=second.rt.Get()&&first.cb.Get()!=second.cb.Get());
     DXGI_SWAP_CHAIN_DESC1 sa{},sb{};assert(SUCCEEDED(first.swap->GetDesc1(&sa))&&SUCCEEDED(second.swap->GetDesc1(&sb)));assert(sa.Format==DXGI_FORMAT_B8G8R8A8_UNORM&&sb.Format==DXGI_FORMAT_R16G16B16A16_FLOAT);assert(sa.Width==64&&sb.Width==32);
     first.load_text("void mainImage(out float4 c,float2 p){c=float4(.1,.2,.3,1);}");second.load_text("void mainImage(out float4 c,float2 p){c=float4(2,3,4,1);}");assert(first.ps&&second.ps);
    }
    assert(DestroyWindow(a)&&DestroyWindow(b));
    // Wait for just the ready output; another output's event is not consumed.
    Runtime runtime;assert(runtime.stop.h);stopEvent=runtime.stop.h;Output x,y;Handle h1(CreateEventW(nullptr,FALSE,FALSE,nullptr)),h2(CreateEventW(nullptr,FALSE,TRUE,nullptr));assert(h1.h&&h2.h);std::vector<HANDLE> handles{stopEvent,h1.h,h2.h};std::vector<Output*> owners{&x,&y};runtime.wait(handles,Clock::now()+std::chrono::milliseconds(100),owners,true);assert(!x.reserved&&y.reserved);assert(WaitForSingleObject(h2.h,0)==WAIT_TIMEOUT);assert(SetEvent(h1.h));handles={stopEvent,h1.h};owners={&x};runtime.wait(handles,Clock::now()+std::chrono::milliseconds(100),owners,false);assert(x.reserved);
    assert(SetEvent(runtime.stop.h));handles={stopEvent};owners.clear();runtime.wait(handles,Clock::now()+std::chrono::seconds(1),owners,false);assert(WaitForSingleObject(runtime.stop.h,0)==WAIT_OBJECT_0);
    std::cout<<"PASS: shared adapter/context/VS, separate SDR/HDR surfaces, readiness selection and cancellation (no presents)\n";
}

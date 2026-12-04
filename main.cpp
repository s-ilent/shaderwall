#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "pacing.h"
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent;
static bool displayOn=true, locked=false, changed=false;
static const GUID displayState={0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
static void check(HRESULT hr,const char* what){if(FAILED(hr)){char b[100];std::snprintf(b,sizeof b,"%s: HRESULT 0x%08lx",what,(unsigned long)hr);throw std::runtime_error(b);}}
static BOOL WINAPI ctrl(DWORD code){if(code==CTRL_C_EVENT||code==CTRL_BREAK_EVENT||code==CTRL_CLOSE_EVENT){SetEvent(stopEvent);return TRUE;}return FALSE;}
static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){
    switch(m){
    case WM_CLOSE: SetEvent(stopEvent);return 0;
    case WM_KEYDOWN: if(a==VK_ESCAPE){SetEvent(stopEvent);return 0;}break;
    case WM_MOUSEACTIVATE: if(GetWindowLongPtrW(w,GWL_STYLE)&WS_CHILD)return MA_NOACTIVATE;break;
    case WM_NCHITTEST: if(GetWindowLongPtrW(w,GWL_STYLE)&WS_CHILD)return HTTRANSPARENT;break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT p;BeginPaint(w,&p);EndPaint(w,&p);return 0;}
    case WM_DISPLAYCHANGE: changed=true;return 0;
    case WM_POWERBROADCAST:
        if(a==PBT_POWERSETTINGCHANGE){auto* p=reinterpret_cast<POWERBROADCAST_SETTING*>(b);if(p&&IsEqualGUID(p->PowerSetting,displayState)&&p->DataLength>=sizeof(DWORD)){DWORD v;std::memcpy(&v,p->Data,sizeof v);displayOn=(v!=0);}}
        return TRUE;
    case WM_WTSSESSION_CHANGE: if(a==WTS_SESSION_LOCK)locked=true;else if(a==WTS_SESSION_UNLOCK)locked=false;return 0;
    }return DefWindowProcW(w,m,a,b);
}
struct Host { HWND parent=nullptr, icons=nullptr; bool raised=false; };
static BOOL CALLBACK findClassic(HWND w,LPARAM p){
    if(FindWindowExW(w,nullptr,L"SHELLDLL_DefView",nullptr)){
        HWND candidate=FindWindowExW(nullptr,w,L"WorkerW",nullptr);
        if(candidate&&!FindWindowExW(candidate,nullptr,L"SHELLDLL_DefView",nullptr)){*reinterpret_cast<HWND*>(p)=candidate;return FALSE;}
    }return TRUE;
}
static Host desktop(){
    HWND prog=FindWindowW(L"Progman",nullptr);if(!prog)return {};
    DWORD_PTR result=0;
    bool raised=(GetWindowLongPtrW(prog,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP)!=0;
    if(raised){
        SendMessageTimeoutW(prog,0x052c,0xD,1,SMTO_ABORTIFHUNG,500,&result);
        HWND icons=FindWindowExW(prog,nullptr,L"SHELLDLL_DefView",nullptr);
        if(icons)return {prog,icons,true};return {};
    }
    SendMessageTimeoutW(prog,0x052c,0,0,SMTO_ABORTIFHUNG,500,&result);
    HWND worker=nullptr;EnumWindows(findClassic,reinterpret_cast<LPARAM>(&worker));return {worker,nullptr,false};
}
struct Monitor {RECT area{},work{}; std::wstring name;};
static BOOL CALLBACK monitorCb(HMONITOR h,HDC,LPRECT,LPARAM p){auto* out=reinterpret_cast<std::vector<Monitor>*>(p);MONITORINFOEXW i{};i.cbSize=sizeof i;if(GetMonitorInfoW(h,reinterpret_cast<MONITORINFO*>(&i)))out->push_back({i.rcMonitor,i.rcWork,i.szDevice});return TRUE;}
static std::vector<Monitor> monitors(){std::vector<Monitor> v;EnumDisplayMonitors(nullptr,nullptr,monitorCb,reinterpret_cast<LPARAM>(&v));return v;}
static bool covered(const Monitor& monitor){
    HWND w=GetForegroundWindow();if(!w||IsIconic(w))return false;
    wchar_t cls[128]{};GetClassNameW(w,cls,128);std::wstring c(cls);
    if(c==L"Progman"||c==L"WorkerW"||c==L"Shell_TrayWnd"||c==L"Shell_SecondaryTrayWnd")return false;
    RECT r{},i{};if(FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof r))&&!GetWindowRect(w,&r))return false;
    if(!IntersectRect(&i,&r,&monitor.work))return false;
    double total=double(monitor.work.right-monitor.work.left)*(monitor.work.bottom-monitor.work.top);
    return total>0&&double(i.right-i.left)*(i.bottom-i.top)>=total*.95;
}
static constexpr char vertexSource[]=R"(
float4 main(uint id: SV_VertexID): SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
})";
static constexpr char header[]=R"(
cbuffer ShaderWall : register(b0) {
    float3 iResolution; float iTime;
    float iTimeDelta; uint iFrame; float2 _padding;
};
)";
static constexpr char footer[]=R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(saturate(c.rgb),1);
})";
static ComPtr<ID3DBlob> compile(const std::string& src,const char* target){
    ComPtr<ID3DBlob> blob,errors; HRESULT hr=D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,"main",target,D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
    if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize())<<'\n';check(hr,"shader compile");return blob;
}
struct alignas(16) Constants {float w,h,z,t,dt;uint32_t frame;float pad[2];};
static_assert(sizeof(Constants)==32);
struct Renderer {
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;ComPtr<IDCompositionTarget> target;ComPtr<IDCompositionVisual> visual;
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11RenderTargetView> rt;
    HANDLE ready=nullptr;UINT w,h;
    Renderer(HWND hwnd,UINT width,UINT height,UINT outputW,UINT outputH):w(width),h(height){
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx),"D3D11CreateDevice");
        ComPtr<IDXGIDevice> dx;check(dev.As(&dx),"IDXGIDevice");ComPtr<IDXGIAdapter> adapter;check(dx->GetAdapter(&adapter),"adapter");
        DXGI_ADAPTER_DESC desc{};adapter->GetDesc(&desc);std::wcout<<L"Adapter: "<<desc.Description<<L'\n';
        ComPtr<IDXGIFactory2> factory;check(adapter->GetParent(IID_PPV_ARGS(&factory)),"DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 sc{};sc.Width=w;sc.Height=h;sc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;sc.SampleDesc.Count=1;sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sc.BufferCount=2;sc.Scaling=DXGI_SCALING_STRETCH;sc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;sc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;sc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        check(factory->CreateSwapChainForComposition(dev.Get(),&sc,nullptr,&swap),"composition swapchain");
        ComPtr<IDXGISwapChain2> s2;check(swap.As(&s2),"swapchain2");check(s2->SetMaximumFrameLatency(1),"frame latency");
        check(DCompositionCreateDevice(dx.Get(),IID_PPV_ARGS(&comp)),"DirectComposition");check(comp->CreateTargetForHwnd(hwnd,TRUE,&target),"composition target");check(comp->CreateVisual(&visual),"visual");check(visual->SetContent(swap.Get()),"visual content");
        D2D_MATRIX_3X2_F matrix{};matrix._11=float(outputW)/w;matrix._22=float(outputH)/h;check(visual->SetTransform(matrix),"visual scale");check(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR),"visual interpolation");check(target->SetRoot(visual.Get()),"root visual");check(comp->Commit(),"composition commit");
        auto code=compile(vertexSource,"vs_5_0");check(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs),"vertex shader");
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(Constants);bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;check(dev->CreateBuffer(&bd,nullptr,&cb),"constant buffer");
        ComPtr<ID3D11Texture2D> back;check(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"backbuffer");check(dev->CreateRenderTargetView(back.Get(),nullptr,&rt),"RTV");
        ready=s2->GetFrameLatencyWaitableObject();if(!ready)throw std::runtime_error("No DXGI frame latency handle");
    }
    ~Renderer(){if(ctx){ctx->ClearState();ctx->Flush();}if(target){target->SetRoot(nullptr);comp->Commit();}if(ready)CloseHandle(ready);}
    void load(const fs::path& path){std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Cannot open shader");std::ostringstream contents;contents<<in.rdbuf();auto code=compile(std::string(header)+"\n#line 1\n"+contents.str()+"\n"+footer,"ps_5_0");ComPtr<ID3D11PixelShader> candidate;check(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&candidate),"pixel shader");ps=candidate;}
    void draw(const Constants& data){
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&data,0,0);ID3D11Buffer* b=cb.Get();ctx->PSSetConstantBuffers(0,1,&b);
        D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};ctx->RSSetViewports(1,&vp);ID3D11RenderTargetView* view=rt.Get();ctx->OMSetRenderTargets(1,&view,nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);ctx->Draw(3,0);
        check(swap->Present(1,0),"Present");
    }
};
int wmain(int argc,wchar_t** argv){
    try{
        fs::path path=L"shaders/aurora.hlsl";double fps=20,scale=.5;int index=-1;bool preview=false,list=false,pause=true;int seconds=0;
        for(int i=1;i<argc;++i){std::wstring a=argv[i];auto value=[&](){if(++i>=argc)throw std::runtime_error("Missing argument value");return std::wstring(argv[i]);};
            if(a==L"--fps")fps=std::stod(value());else if(a==L"--scale")scale=std::stod(value());else if(a==L"--monitor")index=std::stoi(value());else if(a==L"--seconds")seconds=std::stoi(value());else if(a==L"--preview")preview=true;else if(a==L"--list")list=true;else if(a==L"--no-pause")pause=false;else if(a==L"--shader")path=value();else if(a==L"--help"){std::cout<<"ShaderWall [--shader path] [--fps 1..60] [--scale .1..1] [--monitor index] [--preview] [--list] [--no-pause] [--seconds N]\n";return 0;}else throw std::runtime_error("Unknown argument; use --help");}
        if(!std::isfinite(fps)||!std::isfinite(scale)||fps<1||fps>60||scale<.1||scale>1||seconds<0)throw std::runtime_error("Invalid FPS, scale or duration");
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        auto displays=monitors();for(size_t i=0;i<displays.size();++i)std::wcout<<i<<L": "<<displays[i].name<<L" "<<displays[i].area.right-displays[i].area.left<<L"x"<<displays[i].area.bottom-displays[i].area.top<<L'\n';if(list)return 0;
        if(index==-1){for(size_t i=0;i<displays.size();++i)if(displays[i].area.left==0&&displays[i].area.top==0){index=int(i);break;}}
        if(index<0||size_t(index)>=displays.size())throw std::runtime_error("Invalid monitor index");auto monitor=displays[index];
        stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!stopEvent)throw std::runtime_error("CreateEvent failed");SetConsoleCtrlHandler(ctrl,TRUE);
        // The default timer quantum (15.625 ms) quantises a 50 ms wait up to 62.5 ms, capping the
        // pacer at ~16 FPS. A high-resolution waitable timer holds the deadline without
        // timeBeginPeriod's process-wide request, which would defeat the idle-power premise.
        HANDLE frameTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!frameTimer)std::cerr<<"High-resolution timer unavailable; pacing falls back to quantised waits.\n";
        HINSTANCE instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"ShaderWallWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);if(!RegisterClassW(&wc))throw std::runtime_error("RegisterClass failed");
        HWND control=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"ShaderWallControl",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);if(!control)throw std::runtime_error("Control window failed");
        auto power=RegisterPowerSettingNotification(control,&displayState,DEVICE_NOTIFY_WINDOW_HANDLE);BOOL session=WTSRegisterSessionNotification(control,NOTIFY_FOR_THIS_SESSION);
        Host host=preview?Host{}:desktop();if(!preview&&!host.parent)throw std::runtime_error("No safe desktop host found; try --preview");
        int outW=preview?960:monitor.area.right-monitor.area.left,outH=preview?540:monitor.area.bottom-monitor.area.top;
        POINT pt{monitor.area.left,monitor.area.top};if(host.parent)ScreenToClient(host.parent,&pt);else pt={100,100};
        DWORD style=preview?WS_POPUP:WS_CHILD;DWORD ex=WS_EX_NOREDIRECTIONBITMAP|(preview?0:WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW);
        HWND hwnd=CreateWindowExW(ex,wc.lpszClassName,L"ShaderWall (Esc to close preview)",style,pt.x,pt.y,outW,outH,host.parent,nullptr,instance,nullptr);if(!hwnd)throw std::runtime_error("Wallpaper window failed");
        if(host.raised&&!SetWindowPos(hwnd,host.icons,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE))throw std::runtime_error("Cannot position below icons");
        {
            Renderer r(hwnd,UINT(std::max(1.0,std::round(outW*scale))),UINT(std::max(1.0,std::round(outH*scale))),outW,outH);r.load(path);
            if(host.raised){if(!SetWindowPos(hwnd,host.icons,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW))throw std::runtime_error("Cannot show below icons");}
            else ShowWindow(hwnd,preview?SW_SHOW:SW_SHOWNOACTIVATE);
            std::cout<<"Internal resolution: "<<r.w<<'x'<<r.h<<" at <= "<<fps<<" FPS. Ctrl+C to exit.\n";
            auto period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1/fps));auto start=Clock::now(),due=start,last=start,poll=start,report=start;uint32_t frame=0,reported=0;double activeTime=0;bool wasPaused=true;
            std::error_code ec;auto stamp=fs::last_write_time(path,ec);bool paused=false;
            while(WaitForSingleObject(stopEvent,0)!=WAIT_OBJECT_0){
                MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT)SetEvent(stopEvent);TranslateMessage(&msg);DispatchMessageW(&msg);}
                if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0)break;
                auto now=Clock::now();if(changed||!IsWindow(hwnd)||(!preview&&(!IsWindow(host.parent)||(host.raised&&!IsWindow(host.icons))))){std::cout<<"Desktop/display changed; restart ShaderWall.\n";break;}if(seconds&&now-start>=std::chrono::seconds(seconds))break;
                if(now>=poll){poll=now+std::chrono::milliseconds(250);auto t=fs::last_write_time(path,ec);if(!ec&&t!=stamp){stamp=t;try{r.load(path);std::cout<<"Shader reloaded\n";}catch(const std::exception& e){std::cerr<<e.what()<<" (previous shader retained)\n";}}}
                paused=!displayOn||locked||(!preview&&pause&&covered(monitor));
                if(paused!=wasPaused){std::cout<<(paused?"Paused\n":"Rendering\n");last=now;due=now;wasPaused=paused;}
                if(now-report>=std::chrono::seconds(5)){std::cout<<"Present calls/s: "<<double(frame-reported)/std::chrono::duration<double>(now-report).count()<<'\n';reported=frame;report=now;}
                if(!paused&&now>=due){
                    HANDLE handles[]{stopEvent,r.ready};DWORD wait=MsgWaitForMultipleObjectsEx(2,handles,250,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                    if(wait==WAIT_OBJECT_0)break;if(wait==WAIT_FAILED)throw std::runtime_error("Frame wait failed");if(wait!=WAIT_OBJECT_0+1)continue;
                    now=Clock::now();double dt=std::chrono::duration<double>(now-last).count();if(frame==0)dt=0;activeTime+=dt;last=now;
                    Constants data{float(r.w),float(r.h),1,float(activeTime),float(dt),frame,{0,0}};r.draw(data);++frame;
                    // Schedule from the deadline, not from this frame's start, so wake latency cannot
                    // accumulate into a slower cadence. A missed deadline still resyncs to "now".
                    due=next_frame(due,Clock::now(),period);
                }else{HANDLE handles[]{stopEvent,frameTimer};DWORD count=1,ms=INFINITE;
                    if(frameTimer){long long rel=2500000;if(!paused){rel=std::chrono::duration_cast<std::chrono::nanoseconds>(due-now).count()/100;if(rel<1)rel=1;}LARGE_INTEGER t;t.QuadPart=-rel;SetWaitableTimer(frameTimer,&t,0,nullptr,nullptr,FALSE);count=2;}
                    else ms=paused?250:wait_ms(due,now);
                    if(MsgWaitForMultipleObjectsEx(count,handles,ms,QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_FAILED)throw std::runtime_error("Timer wait failed");}
            }
        }
        if(IsWindow(hwnd))DestroyWindow(hwnd);if(session)WTSUnRegisterSessionNotification(control);if(power)UnregisterPowerSettingNotification(power);DestroyWindow(control);SetConsoleCtrlHandler(ctrl,FALSE);if(frameTimer)CloseHandle(frameTimer);CloseHandle(stopEvent);return 0;
    }catch(const std::exception& e){std::cerr<<"ShaderWall: "<<e.what()<<'\n';return 1;}
}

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
#include "gpu_timing.h"
#include "report.h"
#include "telemetry.h"
#include <memory>
#include <cstddef>
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
#include "hdr_output.h"
#include "settings_win.h"
#include "recovery_policy.h"
#include "multi_settings.h"
#include "tray.h"
#include <map>
#include <utility>
#include <io.h>
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent;
static UINT taskbarCreated=0;
static swtray::Tray* activeTray=nullptr;
static bool displayOn=true, locked=false, changed=false;
static const GUID displayState={0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
struct HrError:std::runtime_error {HRESULT code;HrError(HRESULT hr,const char* what):std::runtime_error(what),code(hr){}};
static bool device_lost(HRESULT hr){return hr==DXGI_ERROR_DEVICE_REMOVED||hr==DXGI_ERROR_DEVICE_RESET||hr==DXGI_ERROR_ACCESS_LOST;}
static void check(HRESULT hr,const char* what){if(FAILED(hr)){char b[100];std::snprintf(b,sizeof b,"%s: HRESULT 0x%08lx",what,(unsigned long)hr);throw HrError(hr,b);}}
static BOOL WINAPI ctrl(DWORD code){if(code==CTRL_C_EVENT||code==CTRL_BREAK_EVENT||code==CTRL_CLOSE_EVENT){SetEvent(stopEvent);return TRUE;}return FALSE;}
static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){
    if(taskbarCreated&&m==taskbarCreated){changed=true;if(activeTray)activeTray->dirty=true;return 0;}
    if(m==swtray::callback&&activeTray){activeTray->menu(b);return 0;}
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
struct Host { HWND parent=nullptr, icons=nullptr; bool raised=false; HWND prog=nullptr; DWORD pid=0; };
static BOOL CALLBACK findClassic(HWND w,LPARAM p){
    if(FindWindowExW(w,nullptr,L"SHELLDLL_DefView",nullptr)){
        HWND candidate=FindWindowExW(nullptr,w,L"WorkerW",nullptr);
        if(candidate&&!FindWindowExW(candidate,nullptr,L"SHELLDLL_DefView",nullptr)){*reinterpret_cast<HWND*>(p)=candidate;return FALSE;}
    }return TRUE;
}
static Host desktop(){
    HWND prog=FindWindowW(L"Progman",nullptr);if(!prog)return {};
    DWORD pid=0;GetWindowThreadProcessId(prog,&pid);if(!pid)return {};
    DWORD_PTR result=0;
    bool raised=(GetWindowLongPtrW(prog,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP)!=0;
    if(raised){
        SendMessageTimeoutW(prog,0x052c,0xD,1,SMTO_ABORTIFHUNG,500,&result);
        HWND icons=FindWindowExW(prog,nullptr,L"SHELLDLL_DefView",nullptr);
        if(icons)return {prog,icons,true,prog,pid};return {};
    }
    SendMessageTimeoutW(prog,0x052c,0,0,SMTO_ABORTIFHUNG,500,&result);
    HWND worker=nullptr;EnumWindows(findClassic,reinterpret_cast<LPARAM>(&worker));return {worker,nullptr,false,prog,pid};
}
static bool owned_window(HWND hwnd){return hwnd&&IsWindow(hwnd)&&GetWindowThreadProcessId(hwnd,nullptr)==GetCurrentThreadId();}
static bool valid_host(const Host& h,HWND hwnd){
    if(!h.parent||!IsWindow(h.parent)||!owned_window(hwnd)||GetParent(hwnd)!=h.parent||FindWindowW(L"Progman",nullptr)!=h.prog)return false;
    DWORD pid=0;GetWindowThreadProcessId(h.parent,&pid);if(pid!=h.pid)return false;
    if(h.raised)return IsWindow(h.icons)&&FindWindowExW(h.parent,nullptr,L"SHELLDLL_DefView",nullptr)==h.icons;
    return !FindWindowExW(h.parent,nullptr,L"SHELLDLL_DefView",nullptr);
}
struct Monitor {RECT area{},work{}; std::wstring name,id;bool primary=false;};
static std::wstring monitor_id(const wchar_t* name){
    // A cloned GDI view may represent multiple active physical targets. Do not pin an ambiguous target.
    std::wstring id;for(DWORD i=0;;++i){DISPLAY_DEVICEW d{};d.cb=sizeof d;if(!EnumDisplayDevicesW(name,i,&d,EDD_GET_DEVICE_INTERFACE_NAME))break;
        if((d.StateFlags&DISPLAY_DEVICE_ACTIVE)&&d.DeviceID[0]){if(!id.empty())return {};id=d.DeviceID;}}
    return id;
}
static BOOL CALLBACK monitorCb(HMONITOR h,HDC,LPRECT,LPARAM p){auto* out=reinterpret_cast<std::vector<Monitor>*>(p);MONITORINFOEXW i{};i.cbSize=sizeof i;if(GetMonitorInfoW(h,reinterpret_cast<MONITORINFO*>(&i)))out->push_back({i.rcMonitor,i.rcWork,i.szDevice,monitor_id(i.szDevice),(i.dwFlags&MONITORINFOF_PRIMARY)!=0});return TRUE;}
static std::vector<Monitor> monitors(){std::vector<Monitor> v;EnumDisplayMonitors(nullptr,nullptr,monitorCb,reinterpret_cast<LPARAM>(&v));return v;}
static int select_monitor(const std::vector<Monitor>& displays,const std::wstring& target){
    return swrecovery::unique_index(displays,[&](const Monitor& m){return target==L"primary"?m.primary:(!target.empty()&&!m.id.empty()&&CompareStringOrdinal(m.id.c_str(),-1,target.c_str(),-1,TRUE)==CSTR_EQUAL);});
}
static bool safe_order(const Host& h,HWND hwnd){
    if(!h.raised)return true;
    unsigned count=0;for(HWND w=GetWindow(hwnd,GW_HWNDPREV);w&&count<1024;w=GetWindow(w,GW_HWNDPREV),++count)if(w==h.icons)return true;
    return false;
}
static HWND wallpaper_window(HINSTANCE instance,const Host& host,const Monitor& monitor,bool preview,int outW,int outH){
    POINT pt{monitor.area.left,monitor.area.top};if(host.parent){if(!ScreenToClient(host.parent,&pt))throw std::runtime_error("Cannot map wallpaper coordinates");}else pt={monitor.area.left+100,monitor.area.top+100};
    DWORD style=preview?WS_POPUP:WS_CHILD;DWORD ex=WS_EX_NOREDIRECTIONBITMAP|(preview?0:WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW);
    HWND hwnd=CreateWindowExW(ex,L"ShaderWallWindow",L"ShaderWall (Esc to close preview)",style,pt.x,pt.y,outW,outH,host.parent,nullptr,instance,nullptr);if(!hwnd)throw std::runtime_error("Wallpaper window failed");
    if(!preview&&(!valid_host(host,hwnd)||(host.raised&&!SetWindowPos(hwnd,host.icons,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)))){DestroyWindow(hwnd);throw std::runtime_error("Cannot safely position wallpaper below icons");}
    return hwnd;
}
static void pump_messages(){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT)SetEvent(stopEvent);TranslateMessage(&msg);DispatchMessageW(&msg);}}
static bool recovery_wait(Clock::time_point until){
    for(;;){pump_messages();if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0)return false;auto now=Clock::now();if(now>=until)return true;
        if(MsgWaitForMultipleObjectsEx(1,&stopEvent,wait_ms(until,now),QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_FAILED)throw std::runtime_error("Recovery wait failed");}
}
static bool covered(const Monitor& monitor){
    HWND w=GetForegroundWindow();if(!w||IsIconic(w))return false;
    wchar_t cls[128]{};GetClassNameW(w,cls,128);std::wstring c(cls);
    if(c==L"Progman"||c==L"WorkerW"||c==L"Shell_TrayWnd"||c==L"Shell_SecondaryTrayWnd")return false;
    RECT r{},i{};if(FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof r))&&!GetWindowRect(w,&r))return false;
    if(!IntersectRect(&i,&r,&monitor.work))return false;
    double total=double(monitor.work.right-monitor.work.left)*(monitor.work.bottom-monitor.work.top);
    return total>0&&double(i.right-i.left)*(i.bottom-i.top)>=total*.95;
}
static ComPtr<ID3DBlob> compile(const std::string& src,const char* target){
    ComPtr<ID3DBlob> blob,errors; HRESULT hr=D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,"main",target,D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
    if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize())<<'\n';check(hr,"shader compile");return blob;
}
struct alignas(16) Constants {float w,h,z,t,dt;uint32_t frame;float pad[2];};
static_assert(sizeof(Constants)==32 && offsetof(Constants,t)==12 && offsetof(Constants,dt)==16 && offsetof(Constants,frame)==20);
// A multi-output controller creates one hardware device and immediate context per DXGI adapter.
// Access is serialized on its message-pump thread; feedback and swapchains remain per output.
struct SharedGpu {
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;ComPtr<ID3D11VertexShader> vs;
    explicit SharedGpu(IDXGIAdapter1* a){check(D3D11CreateDevice(a,D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx),"output adapter device");auto code=compile(swnative::vertexSource,"vs_5_0");check(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs),"shared vertex shader");}
};
struct Renderer {
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;ComPtr<IDCompositionTarget> target;ComPtr<IDCompositionVisual> visual;
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;ComPtr<ID3D11Buffer> cb,dateBuffer;ComPtr<ID3D11RenderTargetView> rt;
    HANDLE ready=nullptr;UINT w,h; DXGI_ADAPTER_DESC desc{}; ComPtr<IDXGIAdapter3> memoryAdapter; std::unique_ptr<GpuTiming> timing; std::unique_ptr<swgraph::Graph> graph; bool instrumented=false; bool hdr=false; std::shared_ptr<SharedGpu> shared;
    double vram()const{DXGI_QUERY_VIDEO_MEMORY_INFO i{};return memoryAdapter&&SUCCEEDED(memoryAdapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&i))?double(i.CurrentUsage)/1048576.:na();}
    Renderer(HWND hwnd,UINT width,UINT height,UINT outputW,UINT outputH,bool instrument=false,bool hdrMode=false,std::shared_ptr<SharedGpu> gpu={}):w(width),h(height),instrumented(instrument),hdr(hdrMode),shared(std::move(gpu)){
        if(shared){dev=shared->dev;ctx=shared->ctx;}else check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx),"D3D11CreateDevice");
        ComPtr<IDXGIDevice> dx;check(dev.As(&dx),"IDXGIDevice");ComPtr<IDXGIAdapter> adapter;check(dx->GetAdapter(&adapter),"adapter");
        check(adapter->GetDesc(&desc),"adapter description");if(instrument)adapter.As(&memoryAdapter);std::wcout<<L"Adapter: "<<desc.Description<<L'\n';
        ComPtr<IDXGIFactory2> factory;check(adapter->GetParent(IID_PPV_ARGS(&factory)),"DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 sc{};sc.Width=w;sc.Height=h;sc.Format=hdr?swhdr::format:DXGI_FORMAT_B8G8R8A8_UNORM;sc.SampleDesc.Count=1;sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sc.BufferCount=2;sc.Scaling=DXGI_SCALING_STRETCH;sc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;sc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;sc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        check(factory->CreateSwapChainForComposition(dev.Get(),&sc,nullptr,&swap),"composition swapchain");
        if(hdr){swhdr::configure(swap.Get());std::cout<<"Output: FP16 linear scRGB (1.0 white = 80 nits)\n";}
        ComPtr<IDXGISwapChain2> s2;check(swap.As(&s2),"swapchain2");check(s2->SetMaximumFrameLatency(1),"frame latency");
        check(DCompositionCreateDevice(dx.Get(),IID_PPV_ARGS(&comp)),"DirectComposition");check(comp->CreateTargetForHwnd(hwnd,TRUE,&target),"composition target");check(comp->CreateVisual(&visual),"visual");check(visual->SetContent(swap.Get()),"visual content");
        D2D_MATRIX_3X2_F matrix{};matrix._11=float(outputW)/w;matrix._22=float(outputH)/h;check(visual->SetTransform(matrix),"visual scale");check(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR),"visual interpolation");check(target->SetRoot(visual.Get()),"root visual");check(comp->Commit(),"composition commit");
        if(shared)vs=shared->vs;else{auto code=compile(swnative::vertexSource,"vs_5_0");check(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs),"vertex shader");}
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(Constants);bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;check(dev->CreateBuffer(&bd,nullptr,&cb),"constant buffer");
        ComPtr<ID3D11Texture2D> back;check(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"backbuffer");check(dev->CreateRenderTargetView(back.Get(),nullptr,&rt),"RTV");
        if(instrument){timing=std::make_unique<GpuTiming>(dev.Get());if(!timing->valid)std::cerr<<"GPU timestamp queries unavailable\n";}
        ready=s2->GetFrameLatencyWaitableObject();if(!ready)throw std::runtime_error("No DXGI frame latency handle");
    }
    ~Renderer(){if(ctx){ctx->ClearState();ctx->Flush();}if(target){target->SetRoot(nullptr);comp->Commit();}if(ready)CloseHandle(ready);}
    void load_text(const std::string& source){auto code=compile(swnative::wrap(source,hdr),"ps_5_0");ComPtr<ID3D11PixelShader> candidate;check(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&candidate),"pixel shader");if(graph&&instrumented)timing=std::make_unique<GpuTiming>(dev.Get());graph.reset();ps=candidate;dateBuffer.Reset();}
    void load_prepared(const shader_source::Loaded& shader){
        if(shader.type==shader_source::Kind::Hlsl){load_text(shader.source);return;}
        if(shader.type==shader_source::Kind::Package){
            auto parsed=swp::parse(shader.source);swp::require_mode(parsed,hdr);auto candidate=std::make_unique<swgraph::Graph>(dev.Get(),ctx.Get(),w,h,parsed);
            std::unique_ptr<GpuTiming> newTiming;if(instrumented){newTiming=std::make_unique<GpuTiming>(dev.Get(),candidate->ids);if(!newTiming->valid)std::cerr<<"Graph GPU timing unavailable\n";}
            graph=std::move(candidate);if(instrumented)timing=std::move(newTiming);ps.Reset();dateBuffer.Reset();return;
        }
        bool date=shader_source::uses_date(shader.bytecode);ComPtr<ID3D11PixelShader> candidate;ComPtr<ID3D11Buffer> extra;
        check(dev->CreatePixelShader(shader.bytecode.data(),shader.bytecode.size(),nullptr,&candidate),"compiled pixel shader");
        if(date){D3D11_BUFFER_DESC bd{};bd.ByteWidth=16;bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;check(dev->CreateBuffer(&bd,nullptr,&extra),"date constant buffer");}
        if(graph&&instrumented)timing=std::make_unique<GpuTiming>(dev.Get());graph.reset();ps=candidate;dateBuffer=extra;
    }
    void load(const fs::path& path){load_prepared(shader_source::prepare(path,stopEvent,hdr));}
    void draw(const Constants& data,int phase=-1,double* submit=nullptr,double* present=nullptr){
        auto start=submit?Clock::now():Clock::time_point{};
        if(graph){auto* slot=timing&&phase>=0?timing->start(ctx.Get(),data.frame,phase):nullptr;
            swgraph::Frame frameData{data.w,data.h,data.z,data.t,data.dt,data.frame,{0,0}};graph->draw(frameData,vs.Get(),rt.Get(),timing.get(),slot);if(slot)timing->end(ctx.Get(),slot);
        }else{
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&data,0,0);ID3D11Buffer* b=cb.Get();ctx->PSSetConstantBuffers(0,1,&b);
        if(shared&&!dateBuffer){ID3D11Buffer* empty=nullptr;ctx->PSSetConstantBuffers(1,1,&empty);}
        if(dateBuffer){SYSTEMTIME t{};GetLocalTime(&t);float date[4]{float(t.wYear),float(t.wMonth-1),float(t.wDay),float(t.wHour*3600+t.wMinute*60+t.wSecond)+float(t.wMilliseconds)*.001f};ctx->UpdateSubresource(dateBuffer.Get(),0,nullptr,date,0,0);ID3D11Buffer* extra=dateBuffer.Get();ctx->PSSetConstantBuffers(1,1,&extra);}
        D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};ctx->RSSetViewports(1,&vp);ID3D11RenderTargetView* view=rt.Get();ctx->OMSetRenderTargets(1,&view,nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);auto* slot=timing&&phase>=0?timing->start(ctx.Get(),data.frame,phase):nullptr;ctx->Draw(3,0);if(slot)timing->end(ctx.Get(),slot);
        }
        auto before=submit?Clock::now():Clock::time_point{};
        check(swap->Present(1,0),"Present");
        if(submit)*submit=std::chrono::duration<double,std::milli>(before-start).count();if(present)*present=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
    }
};
#include "multi_controller.h"
#include "version.h"
int wmain(int argc,wchar_t** argv){
    try{
        if(argc==2&&std::wstring(argv[1])==L"--version"){std::cout<<"ShaderWall " SW_VERSION_LABEL "\n";return 0;}
        if(swmulti_win::requested(argc,argv))return swmulti_win::entry(argc,argv);
        fs::path config;bool noConfig=false,customConfig=false,saveSettings=false,printSettings=false;
        // Scan options that select the config before applying ordinary CLI overrides. Skip value operands.
        for(int i=1;i<argc;++i){std::wstring a=argv[i];if(a==L"--help"){std::cout<<"ShaderWall [--multi | --all | --tray] [--install-autostart | --remove-autostart | --autostart-status] (see README)\nSingle-output: ShaderWall [--config FILE | --no-config] [--print-settings | --save-settings] [--shader FILE] [--fps 1..60] [--scale .1..1] [--monitor N|primary] [--hdr|--sdr] [--pause|--no-pause] [--recover|--no-recovery] [--preview] [--list] [--hdr-info] [--seconds N] [--stats] [--benchmark | --benchmark-sweep] [--repeat N] [--phase-seconds N] [--warmup N] [--output prefix] [--no-telemetry] [--resident]\n";return 0;}
            if(a==L"--config"){if(customConfig||++i>=argc)throw std::runtime_error("Expected one --config FILE");customConfig=true;config=fs::absolute(argv[i]);}
            else if(a==L"--no-config")noConfig=true;else if(a==L"--save-settings")saveSettings=true;else if(a==L"--print-settings")printSettings=true;
            else if(a==L"--shader"||a==L"--fps"||a==L"--scale"||a==L"--monitor"||a==L"--seconds"||a==L"--repeat"||a==L"--phase-seconds"||a==L"--warmup"||a==L"--output"){if(++i>=argc)throw std::runtime_error("Missing argument value");}}
        if(noConfig&&(customConfig||saveSettings))throw std::runtime_error("--no-config cannot be combined with --config or --save-settings");
        if(saveSettings&&printSettings)throw std::runtime_error("Choose --save-settings or --print-settings");
        swsettings::Settings settings;
        if(!noConfig){if(!customConfig)config=swsettings::default_path();if(fs::exists(config))settings=swsettings::load(config);else if(customConfig&&!saveSettings)throw std::runtime_error("Settings file does not exist");}
        fs::path path;double fps=settings.fps,scale=settings.scale;int index=-1;bool explicitMonitor=false,numericMonitor=false,preview=false,list=false,pause=settings.pause,hdr=settings.hdr,hdrInfo=false,explicitShader=false,recovery=settings.recovery;int seconds=0;bool stats=false,benchmark=false,sweep=false,telemetry=true,resident=false;int repeats=0,phaseSeconds=60,warmup=15;fs::path prefix;
        auto cli_number=[](const std::wstring& v){size_t n=0;double x=std::stod(v,&n);if(n!=v.size())throw std::runtime_error("Invalid numeric argument");return x;};
        auto cli_int=[](const std::wstring& v){size_t n=0;int x=std::stoi(v,&n);if(n!=v.size())throw std::runtime_error("Invalid integer argument");return x;};
        for(int i=1;i<argc;++i){std::wstring a=argv[i];auto value=[&](){if(++i>=argc)throw std::runtime_error("Missing argument value");return std::wstring(argv[i]);};
            if(a==L"--config"){(void)value();}else if(a==L"--no-config"||a==L"--save-settings"||a==L"--print-settings"){}
            else if(a==L"--fps")fps=cli_number(value());else if(a==L"--scale")scale=cli_number(value());else if(a==L"--monitor"){auto v=value();explicitMonitor=true;numericMonitor=v!=L"primary";if(!numericMonitor)index=-1;else{index=cli_int(v);if(index<0)throw std::runtime_error("Invalid monitor index");}}else if(a==L"--seconds")seconds=cli_int(value());else if(a==L"--stats")stats=true;else if(a==L"--benchmark")benchmark=true;else if(a==L"--benchmark-sweep"){benchmark=true;sweep=true;}else if(a==L"--resident")resident=true;else if(a==L"--no-telemetry")telemetry=false;else if(a==L"--repeat")repeats=cli_int(value());else if(a==L"--phase-seconds")phaseSeconds=cli_int(value());else if(a==L"--warmup")warmup=cli_int(value());else if(a==L"--output")prefix=value();else if(a==L"--preview")preview=true;else if(a==L"--list")list=true;else if(a==L"--no-pause")pause=false;else if(a==L"--pause")pause=true;else if(a==L"--hdr")hdr=true;else if(a==L"--sdr")hdr=false;else if(a==L"--recover")recovery=true;else if(a==L"--no-recovery")recovery=false;else if(a==L"--hdr-info")hdrInfo=true;else if(a==L"--shader"){path=fs::absolute(value());explicitShader=true;}else throw std::runtime_error("Unknown argument; use --help");}
        settings.hdr=hdr;settings.fps=fps;settings.scale=scale;settings.pause=pause;settings.recovery=recovery;
        if(!explicitShader)path=swsettings::resolve_shader(settings,config,shader_source::executable_dir());
        path=fs::absolute(path).lexically_normal();
        if((saveSettings||printSettings)&&(preview||list||hdrInfo||stats||benchmark||seconds||resident||!prefix.empty()))throw std::runtime_error("Settings commands cannot be combined with transient run modes");
        if(!std::isfinite(fps)||!std::isfinite(scale)||fps<1||fps>60||scale<.1||scale>1||seconds<0)throw std::runtime_error("Invalid FPS, scale or duration");
        if(repeats<0||repeats>20||phaseSeconds<5||phaseSeconds>600||warmup<0||warmup>=phaseSeconds-2)throw std::runtime_error("Invalid benchmark duration/repeat");
        if(benchmark&&(preview||seconds||stats))throw std::runtime_error("Benchmark requires wallpaper mode; use --phase-seconds rather than --seconds");
        if(resident&&(!benchmark||warmup<2))throw std::runtime_error("--resident requires a benchmark with at least 2 seconds warmup");
        if(!repeats)repeats=sweep?1:3;
        if(prefix.empty()){SYSTEMTIME t{};GetLocalTime(&t);wchar_t b[128];swprintf_s(b,128,L"ShaderWall-%04u%02u%02u-%02u%02u%02u-%lu",unsigned(t.wYear),unsigned(t.wMonth),unsigned(t.wDay),unsigned(t.wHour),unsigned(t.wMinute),unsigned(t.wSecond),GetCurrentProcessId());prefix=b;}
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        std::wstring targetName=explicitMonitor?L"primary":fs::u8path(settings.monitor).wstring();
        std::vector<Monitor> displays;Monitor monitor;
        if(!(saveSettings||printSettings)||numericMonitor){
            displays=monitors();if(!(saveSettings||printSettings))for(size_t i=0;i<displays.size();++i)std::wcout<<i<<L": "<<displays[i].name<<L" "<<displays[i].area.right-displays[i].area.left<<L"x"<<displays[i].area.bottom-displays[i].area.top<<(displays[i].primary?L" (primary)":L"")<<L'\n';if(list)return 0;
            if(!numericMonitor)index=select_monitor(displays,targetName);
            if(index<0||size_t(index)>=displays.size())throw std::runtime_error("Selected monitor unavailable or ambiguous; use --list and --monitor N|primary");monitor=displays[static_cast<size_t>(index)];
            if(numericMonitor)targetName=monitor.id;
        }
        if(saveSettings||printSettings){
            if(targetName.empty())throw std::runtime_error("Selected monitor has no unique interface path; select primary instead");
            if(numericMonitor&&select_monitor(displays,targetName)!=index)throw std::runtime_error("Selected monitor interface path is ambiguous");
            settings.monitor=fs::path(targetName).u8string();
            // Empty shader keeps the built-in SDR/HDR default dynamic. Explicit and configured paths become absolute.
            if(explicitShader||!settings.shader.empty()||printSettings)settings.shader=path.u8string();
            if(saveSettings){if(!fs::is_regular_file(path))throw std::runtime_error("Cannot save missing shader file");(void)shader_source::kind(path);swsettings::atomic_save(config,settings);std::wcout<<L"Settings saved: "<<config.wstring()<<L'\n';}else std::cout<<swsettings::serialize(settings);return 0;
        }
        swmulti_win::SessionLease lease(!preview);
        const bool canRecover=recovery&&!preview&&!benchmark&&!targetName.empty()&&select_monitor(displays,targetName)==index;
        if(recovery&&!preview&&!benchmark&&!canRecover)std::cerr<<"Monitor lacks a unique identity; desktop recovery disabled for this run\n";
        std::unique_ptr<swhdr::MonitorProbe> hdrProbe;
        if(hdr||hdrInfo){hdrProbe=std::make_unique<swhdr::MonitorProbe>(monitor.name);if(hdrInfo){swhdr::MonitorProbe::print(hdrProbe->read());return 0;}hdrProbe->verify(true);}
        stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!stopEvent)throw std::runtime_error("CreateEvent failed");SetConsoleCtrlHandler(ctrl,TRUE);
        // The default timer quantum (15.625 ms) quantises a 50 ms wait up to 62.5 ms, capping the
        // pacer at ~16 FPS. A high-resolution waitable timer holds the deadline without
        // timeBeginPeriod's process-wide request, which would defeat the idle-power premise.
        HANDLE frameTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!frameTimer)std::cerr<<"High-resolution timer unavailable; pacing falls back to quantised waits.\n";
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");if(!taskbarCreated)std::cerr<<"TaskbarCreated registration failed; polling host identity instead\n";
        HINSTANCE instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"ShaderWallWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);if(!RegisterClassW(&wc))throw std::runtime_error("RegisterClass failed");
        HWND control=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"ShaderWallControl",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);if(!control)throw std::runtime_error("Control window failed");
        auto power=RegisterPowerSettingNotification(control,&displayState,DEVICE_NOTIFY_WINDOW_HANDLE);if(!power)std::cerr<<"Display notification registration failed: "<<GetLastError()<<'\n';BOOL session=WTSRegisterSessionNotification(control,NOTIFY_FOR_THIS_SESSION);if(!session)std::cerr<<"Session notification registration failed: "<<GetLastError()<<'\n';
        Host host=preview?Host{}:desktop();
        if(!preview&&!host.parent&&canRecover){swrecovery::Retry startup;while(!host.parent&&!startup.exhausted()){
            if(!recovery_wait(Clock::now()+std::chrono::milliseconds(startup.delay_ms())))return 0;
            if(!displayOn||locked)continue;startup.attempted();std::cout<<"Waiting for desktop host (attempt "<<startup.attempts<<")\n";host=desktop();}
        }
        if(!preview&&!host.parent)throw std::runtime_error("No safe desktop host found; try --preview");
        int outW=preview?960:monitor.area.right-monitor.area.left,outH=preview?540:monitor.area.bottom-monitor.area.top;
        HWND hwnd=wallpaper_window(instance,host,monitor,preview,outW,outH);
        bool recoveryFailed=false;
        {
            const bool instrument=benchmark||stats;
            auto makeRenderer=[&](double sc){return std::make_unique<Renderer>(hwnd,UINT(std::max(1.0,std::round(outW*sc))),UINT(std::max(1.0,std::round(outH*sc))),outW,outH,instrument,hdr);};
            auto show=[&](){if(!preview&&!valid_host(host,hwnd))throw std::runtime_error("Desktop host disappeared before show");if(host.raised){if(!SetWindowPos(hwnd,host.icons,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW))throw std::runtime_error("Cannot show below icons");}else ShowWindow(hwnd,preview?SW_SHOW:SW_SHOWNOACTIVATE);if(!preview&&!safe_order(host,hwnd)){if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);throw std::runtime_error("Wallpaper is not below desktop icons");}};
            std::unique_ptr<shader_source::Loaded> benchmarkSource;
            if(benchmark)benchmarkSource=std::make_unique<shader_source::Loaded>(shader_source::prepare(path,stopEvent,hdr));
            // Reject stale outputs before the report opens its CSVs: a refused start must not leave
            // empty report files behind that make the prefix unusable on the next attempt.
            fs::path snapshotPath,compiledPath;
            if(benchmark){snapshotPath=prefix;snapshotPath+=L"-shader";snapshotPath+=shader_source::extension(benchmarkSource->type);if(benchmarkSource->type==shader_source::Kind::Glsl||benchmarkSource->type==shader_source::Kind::Json){compiledPath=prefix;compiledPath+=L"-compiled.dxbc";}if(fs::exists(snapshotPath)||(!compiledPath.empty()&&fs::exists(compiledPath)))throw std::runtime_error("Shader snapshot already exists");}
            std::unique_ptr<shader_source::Loaded> lastGood;
            auto r=makeRenderer(scale);if(benchmark)r->load_prepared(*benchmarkSource);else if(canRecover){lastGood=std::make_unique<shader_source::Loaded>(shader_source::prepare(path,stopEvent,hdr));r->load_prepared(*lastGood);}else r->load(path);
            auto desc=r->desc;std::unique_ptr<Nvml> nv;if(instrument){nv=std::make_unique<Nvml>(telemetry,desc);std::cout<<"Telemetry: "<<nv->status<<" "<<nv->pci<<'\n';}
            Report results(benchmark,prefix);results.outputWidth=outW;results.outputHeight=outH;results.shaderPath=fs::absolute(path).u8string();results.foregroundPause=pause;results.hdrOutput=hdr;
            auto phases=benchmark?plan(fps,scale,sweep,repeats,resident):std::vector<PhaseSpec>{};
            size_t phaseIndex=0;int phase=-1,generation=0;bool complete=false;
            auto start=Clock::now(),phaseStart=start,measureStart=start,sampleAt=start,reportAt=start,poll=start,due=start,last=start,previous=start,loopLast=start,hdrCheck=start+std::chrono::seconds(2),deviceCheck=start,hostCheck=start;
            auto period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1/fps));
            double cpuLast=na();auto cpuAt=start;uint32_t frame=0,reported=0;double activeTime=0;bool wasPaused=true,havePrevious=false,measuring=false,paused=false;unsigned lastReasons=0;
            std::error_code ec;auto stamp=fs::last_write_time(path,ec);
            auto drain=[&](){if(r&&r->timing)r->timing->poll(r->ctx.Get(),[&](int p,uint64_t id,double ms){if(benchmark)results.gpu(p,id,ms);else if(stats&&p==generation)results.gpu(phase,id,ms);},[&](int p,uint64_t id,unsigned pass,double ms){if(benchmark)results.pass_gpu(p,id,pass,ms);else if(stats&&p==generation)results.pass_gpu(phase,id,pass,ms);});};
            auto finish=[&](Clock::time_point now,bool done){if(phase<0)return;drain();auto& q=results.phases.at(phase);q.residentPrimed=q.spec.kind=="resident"&&frame>0;q.duration=measuring?std::max(0.,std::chrono::duration<double>(now-measureStart).count()):0.;q.complete=done;if(r&&r->timing){q.skipped=r->timing->skipped;q.rejected=r->timing->rejected;q.pending=r->timing->pending();}results.print(phase);};
            swrecovery::Retry retry;auto attachedAt=Clock::now();
            auto recover=[&](const char* reason)->bool{
                std::cout<<"Recovery requested: "<<reason<<'\n';
                if(!canRecover){std::cout<<"Recovery disabled for this mode; stopping\n";return false;}
                if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);
                if(stats){finish(Clock::now(),false);results.phases.clear();phase=-1;++generation;}
                r.reset();nv.reset();if(owned_window(hwnd))DestroyWindow(hwnd);hwnd=nullptr;hdrProbe.reset();
                while(!retry.exhausted()){
                    if(seconds&&Clock::now()-start>=std::chrono::seconds(seconds))return false;
                    // Do not allocate a new renderer while the session is locked or the display is asleep.
                    if(!displayOn||locked){if(!recovery_wait(Clock::now()+std::chrono::milliseconds(250)))return false;continue;}
                    auto until=Clock::now()+std::chrono::milliseconds(retry.delay_ms());if(seconds)until=std::min(until,start+std::chrono::seconds(seconds));
                    if(!recovery_wait(until))return false;if(seconds&&Clock::now()-start>=std::chrono::seconds(seconds))return false;if(!displayOn||locked)continue;
                    retry.attempted();std::cout<<"Recovery attempt "<<retry.attempts<<'/'<<swrecovery::Retry::max_attempts<<'\n';
                    try{
                        changed=false;auto available=monitors();int selected=select_monitor(available,targetName);if(selected<0)throw std::runtime_error("Selected monitor unavailable or ambiguous");monitor=available[static_cast<size_t>(selected)];
                        if(hdr){hdrProbe=std::make_unique<swhdr::MonitorProbe>(monitor.name);hdrProbe->verify();}
                        host=desktop();if(!host.parent)throw std::runtime_error("No safe desktop host available");
                        outW=monitor.area.right-monitor.area.left;outH=monitor.area.bottom-monitor.area.top;
                        hwnd=wallpaper_window(instance,host,monitor,false,outW,outH);
                        r=makeRenderer(scale);r->load_prepared(*lastGood);desc=r->desc;
                        if(stats)nv=std::make_unique<Nvml>(telemetry,desc);
                        pump_messages();if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0||(seconds&&Clock::now()-start>=std::chrono::seconds(seconds)))return false;
                        if(changed||!valid_host(host,hwnd)||!displayOn||locked)throw std::runtime_error("Desktop changed again during attachment");
                        show();if(stats)phase=results.add({"live",fps,scale,0,0});attachedAt=Clock::now();due=last=previous=loopLast=reportAt=measureStart=cpuAt=attachedAt;sampleAt=attachedAt+std::chrono::seconds(1);hdrCheck=attachedAt+std::chrono::seconds(2);deviceCheck=hostCheck=attachedAt;cpuLast=stats?process_cpu_seconds():na();
                        frame=reported=0;activeTime=0;wasPaused=true;havePrevious=false;lastReasons=0;
                        results.outputWidth=outW;results.outputHeight=outH;std::cout<<"Recovery attached; animation and feedback reset\n";return true;
                    }catch(const std::exception& e){std::cerr<<"Recovery deferred: "<<e.what()<<'\n';if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);r.reset();nv.reset();if(owned_window(hwnd))DestroyWindow(hwnd);hwnd=nullptr;hdrProbe.reset();}
                }
                recoveryFailed=true;std::cerr<<"Recovery attempts exhausted; exiting without a wallpaper\n";return false;
            };
            auto beginPhase=[&](){
                if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);r.reset();const auto& p=phases.at(phaseIndex);phase=results.add(p);
                if(p.kind!="idle") {r=makeRenderer(p.scale);if(std::memcmp(&r->desc.AdapterLuid,&desc.AdapterLuid,sizeof(LUID))!=0)throw std::runtime_error("Rendering adapter changed during benchmark");if(p.kind=="solid")r->load_text(hdr?"void mainImage(out float4 c,float2 p){c=float4(.001935,.003501,.005467,1);}":"void mainImage(out float4 c,float2 p){c=float4(.025,.045,.065,1);}");else r->load_prepared(*benchmarkSource);show();}
                period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1/p.fps));phaseStart=Clock::now();measureStart=phaseStart+std::chrono::seconds(warmup);due=last=previous=loopLast=phaseStart;sampleAt=measureStart;cpuAt=phaseStart;cpuLast=process_cpu_seconds();frame=0;activeTime=0;wasPaused=true;havePrevious=false;measuring=false;
                std::cout<<"Phase "<<phaseIndex+1<<'/'<<phases.size()<<" "<<p.kind<<" "<<p.fps<<" FPS scale "<<p.scale<<" (warmup "<<warmup<<" s)\n";
            };
            if(benchmark){shader_source::write(snapshotPath,benchmarkSource->source);if(!compiledPath.empty())shader_source::write(compiledPath,benchmarkSource->bytecode);std::wcout<<L"Benchmark output: "<<prefix.wstring()<<L"; minimize console, keep desktop idle.\n";beginPhase();results.save(nv->status,nv->pci,false,warmup,phaseSeconds);}
            else{if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0)return 0;show();std::cout<<"Internal resolution: "<<r->w<<'x'<<r->h<<" at <= "<<fps<<" FPS. Ctrl+C to exit.\n";if(stats){phase=results.add({"live",fps,scale,0,0});measuring=true;cpuLast=process_cpu_seconds();sampleAt=Clock::now()+std::chrono::seconds(1);}}
            while(WaitForSingleObject(stopEvent,0)!=WAIT_OBJECT_0){
                pump_messages();
                if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0)break;
                auto now=Clock::now();if(seconds&&now-start>=std::chrono::seconds(seconds))break;
                retry.healthy(now-attachedAt);
                bool hostInvalid=!owned_window(hwnd);
                if(!preview&&now>=hostCheck){hostCheck=now+std::chrono::milliseconds(250);hostInvalid=hostInvalid||!valid_host(host,hwnd)||!safe_order(host,hwnd);}
                if(changed||hostInvalid){if(recover("desktop/display topology changed"))continue;break;}
                if(hdrProbe&&displayOn&&!locked&&now>=hdrCheck){hdrCheck=now+std::chrono::seconds(2);try{hdrProbe->verify();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';if(recover("HDR output unavailable"))continue;break;}}
                if(r&&now>=deviceCheck){deviceCheck=now+std::chrono::milliseconds(250);auto removed=r->dev->GetDeviceRemovedReason();if(FAILED(removed)){if(!device_lost(removed)){std::cerr<<"Non-recoverable device failure; refusing GPU restart (HRESULT "<<std::hex<<static_cast<unsigned long>(removed)<<std::dec<<")\n";recoveryFailed=true;break;}if(recover("D3D11 device removed"))continue;break;}}
                if(benchmark&&now-phaseStart>=std::chrono::seconds(phaseSeconds)){if(measuring&&(!displayOn||locked||(!preview&&pause&&covered(monitor))))results.phases.at(phase).pausedSeconds+=std::chrono::duration<double>(now-loopLast).count();finish(now,true);if(++phaseIndex==phases.size()){complete=true;phase=-1;break;}results.save(nv->status,nv->pci,false,warmup,phaseSeconds);beginPhase();continue;}
                if(benchmark&&!measuring&&now>=measureStart){measuring=true;measureStart=now;sampleAt=now+std::chrono::seconds(1);cpuAt=now;cpuLast=process_cpu_seconds();havePrevious=false;loopLast=now;}
                if(!benchmark&&now>=poll){poll=now+std::chrono::milliseconds(250);auto t=fs::last_write_time(path,ec);if(!ec&&t!=stamp){stamp=t;auto reloadStart=Clock::now();try{if(canRecover){auto candidate=std::make_unique<shader_source::Loaded>(shader_source::prepare(path,stopEvent,hdr));r->load_prepared(*candidate);lastGood=std::move(candidate);}else r->load(path);std::cout<<"Shader reloaded\n";}catch(const std::exception& e){std::cerr<<e.what()<<" (previous shader retained)\n";}auto reloadEnd=Clock::now();if(shader_source::kind(path)!=shader_source::Kind::Hlsl){last+=reloadEnd-reloadStart;due=reloadEnd;havePrevious=false;now=reloadEnd;}if(WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0)break;}}
                unsigned reasons=(!displayOn?1u:0u)|(locked?2u:0u)|((!preview&&pause&&covered(monitor))?4u:0u);bool blocked=reasons!=0;
                if(reasons!=lastReasons){std::cout<<"Pause reasons:"<<(reasons&1?" display-off":"")<<(reasons&2?" session-lock":"")<<(reasons&4?" foreground-covered":"")<<(reasons==0?" none":"")<<'\n';lastReasons=reasons;}
                bool residentPhase=benchmark&&phases[phaseIndex].kind=="resident";paused=!r||blocked||(residentPhase&&(frame>0||measuring));
                if(instrument&&measuring&&phase>=0&&blocked)results.phases.at(phase).pausedSeconds+=std::chrono::duration<double>(now-loopLast).count();loopLast=now;
                if(paused!=wasPaused){if(!benchmark)std::cout<<(paused?"Paused\n":"Rendering\n");last=now;due=now;wasPaused=paused;havePrevious=false;}
                if(instrument){drain();if(measuring&&now>=sampleAt){double cpu=process_cpu_seconds(),elapsed=std::chrono::duration<double>(now-cpuAt).count();results.sample(phase,std::chrono::duration<double>(now-measureStart).count(),nv->sample(),elapsed>0?(cpu-cpuLast)*100/elapsed:na(),working_set_mib(),r?r->vram():na());cpuLast=cpu;cpuAt=now;sampleAt=now+std::chrono::seconds(1);}}
                if(!benchmark&&now-reportAt>=std::chrono::seconds(5)){std::cout<<"Present calls/s: "<<double(frame-reported)/std::chrono::duration<double>(now-reportAt).count()<<'\n';reported=frame;reportAt=now;if(stats){finish(now,true);auto spec=results.phases[0].spec;results.phases.clear();phase=results.add(spec);++generation;measureStart=now;havePrevious=false;if(r->timing){r->timing->skipped=0;r->timing->rejected=0;}}}
                if(!paused&&now>=due){
                    HANDLE handles[]{stopEvent,r->ready};DWORD wait=MsgWaitForMultipleObjectsEx(2,handles,250,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                    if(wait==WAIT_OBJECT_0)break;if(wait==WAIT_FAILED)throw std::runtime_error("Frame wait failed");if(wait!=WAIT_OBJECT_0+1)continue;
                    now=Clock::now();if(benchmark&&now-phaseStart>=std::chrono::seconds(phaseSeconds))continue;
                    double dt=std::chrono::duration<double>(now-last).count();if(frame==0)dt=0;activeTime+=dt;last=now;
                    Constants data{float(r->w),float(r->h),1,float(activeTime),float(dt),frame,{0,0}};
                    double submit=na(),present=na();bool record=instrument&&measuring;
                    try{r->draw(data,record?(benchmark?phase:generation):-1,record?&submit:nullptr,record?&present:nullptr);}catch(const HrError& e){auto removed=r->dev->GetDeviceRemovedReason();if(FAILED(removed)&&!device_lost(removed)){std::cerr<<"Non-recoverable device failure; refusing GPU restart\n";recoveryFailed=true;break;}if(device_lost(e.code)||device_lost(removed)){if(recover(e.what()))continue;break;}throw;}++frame;
                    auto finished=Clock::now();if(record){unsigned missed=unsigned(std::max(Clock::duration::zero(),finished-due)/period);results.frame(phase,frame-1,std::chrono::duration<double>(now-measureStart).count(),submit,present,havePrevious?std::chrono::duration<double,std::milli>(now-previous).count():na(),missed);previous=now;havePrevious=true;}
                    due=next_frame(due,finished,period);
                }else{HANDLE handles[]{stopEvent,frameTimer};DWORD count=1,ms=paused?250:wait_ms(due,now);
                    if(frameTimer&&!paused){long long rel=std::chrono::duration_cast<std::chrono::nanoseconds>(due-now).count()/100;if(rel<1)rel=1;LARGE_INTEGER t;t.QuadPart=-rel;if(SetWaitableTimer(frameTimer,&t,0,nullptr,nullptr,FALSE)){count=2;ms=INFINITE;}else{std::cerr<<"SetWaitableTimer failed; switching to normal waits: "<<GetLastError()<<'\n';CloseHandle(frameTimer);frameTimer=nullptr;}}
                    if(MsgWaitForMultipleObjectsEx(count,handles,ms,QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_FAILED)throw std::runtime_error("Timer wait failed");}
            }
            if(phase>=0&&instrument)finish(Clock::now(),false);
            if(owned_window(hwnd))ShowWindow(hwnd,SW_HIDE);r.reset();if(benchmark){results.save(nv->status,nv->pci,complete,warmup,phaseSeconds);std::cout<<(complete?"Benchmark completed.\n":"Benchmark interrupted; partial results saved.\n");}
        }
        if(owned_window(hwnd))DestroyWindow(hwnd);if(session)WTSUnRegisterSessionNotification(control);if(power)UnregisterPowerSettingNotification(power);DestroyWindow(control);SetConsoleCtrlHandler(ctrl,FALSE);if(frameTimer)CloseHandle(frameTimer);CloseHandle(stopEvent);return recoveryFailed?1:0;
    }catch(const std::exception& e){std::cerr<<"ShaderWall: "<<e.what()<<'\n';return 1;}
}

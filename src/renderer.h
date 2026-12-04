#pragma once
#include "static_reflection.h"
// Shared renderer.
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
    HANDLE ready=nullptr;UINT w,h; DXGI_ADAPTER_DESC desc{}; ComPtr<IDXGIAdapter3> memoryAdapter; std::unique_ptr<GpuTiming> timing; std::unique_ptr<swgraph::Graph> graph; bool instrumented=false; bool adaptive=false; bool hdr=false; std::shared_ptr<SharedGpu> shared;
    swstatic::Latch cadence;
    bool needs_frame(bool continuous=false) const noexcept{return cadence.needs_frame(continuous);}
    void classify(bool isStatic){if(adaptive&&!isStatic&&(!timing||!timing->valid))std::cerr<<"Adaptive GPU budget unavailable; configured FPS retained\n";cadence.loaded(isStatic);std::cout<<(isStatic?"Shader cadence: static (render once)\n":"Shader cadence: continuous\n");}
    double vram()const{DXGI_QUERY_VIDEO_MEMORY_INFO i{};return memoryAdapter&&SUCCEEDED(memoryAdapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&i))?double(i.CurrentUsage)/1048576.:na();}
    Renderer(HWND hwnd,UINT width,UINT height,UINT outputW,UINT outputH,bool instrument=false,bool hdrMode=false,std::shared_ptr<SharedGpu> gpu={},bool adaptiveMode=false):w(width),h(height),instrumented(instrument),adaptive(adaptiveMode),hdr(hdrMode),shared(std::move(gpu)){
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
        if(instrument||adaptive){timing=std::make_unique<GpuTiming>(dev.Get());if(!timing->valid)std::cerr<<"GPU timestamp queries unavailable\n";}
        ready=s2->GetFrameLatencyWaitableObject();if(!ready)throw std::runtime_error("No DXGI frame latency handle");
    }
    // Application-owned off-screen target, no swapchain or desktop attachment.
    Renderer(ID3D11Device* device,ID3D11DeviceContext* context,UINT width,UINT height,bool hdrMode):w(width),h(height),hdr(hdrMode){
        dev=device;ctx=context;auto code=compile(swnative::vertexSource,"vs_5_0");check(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs),"preview vertex shader");
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(Constants);bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;check(dev->CreateBuffer(&bd,nullptr,&cb),"preview constants");
        D3D11_TEXTURE2D_DESC td{};td.Width=w;td.Height=h;td.MipLevels=1;td.ArraySize=1;td.Format=hdr?swhdr::format:DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;check(dev->CreateTexture2D(&td,nullptr,&texture),"preview texture");check(dev->CreateRenderTargetView(texture.Get(),nullptr,&rt),"preview target");
    }
    ~Renderer(){if(ctx){ctx->ClearState();ctx->Flush();}if(target){target->SetRoot(nullptr);comp->Commit();}if(ready)CloseHandle(ready);}
    void load_text(const std::string& source){auto code=compile(swnative::wrap(source,hdr),"ps_5_0");ComPtr<ID3D11PixelShader> candidate;check(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&candidate),"pixel shader");if((graph&&instrumented)||(adaptive&&!instrumented))timing=std::make_unique<GpuTiming>(dev.Get());graph.reset();ps=candidate;dateBuffer.Reset();classify(swstatic::is_static(code->GetBufferPointer(),code->GetBufferSize()));}
    void load_prepared(const shader_source::Loaded& shader){
        if(shader.type==shader_source::Kind::Hlsl){load_text(shader.source);return;}
        if(shader.type==shader_source::Kind::Package){
            auto parsed=swp::parse(shader.source);swp::require_mode(parsed,hdr);auto candidate=std::make_unique<swgraph::Graph>(dev.Get(),ctx.Get(),w,h,parsed);
            std::unique_ptr<GpuTiming> newTiming;if(instrumented||adaptive){newTiming=std::make_unique<GpuTiming>(dev.Get(),instrumented?candidate->ids:std::array<bool,5>{});if(!newTiming->valid)std::cerr<<"Graph GPU timing unavailable\n";}
            bool isStatic=swstatic::package_static(parsed);
            graph=std::move(candidate);if(instrumented||adaptive)timing=std::move(newTiming);ps.Reset();dateBuffer.Reset();classify(isStatic);return;
        }
        bool date=shader_source::uses_date(shader.bytecode);ComPtr<ID3D11PixelShader> candidate;ComPtr<ID3D11Buffer> extra;
        check(dev->CreatePixelShader(shader.bytecode.data(),shader.bytecode.size(),nullptr,&candidate),"compiled pixel shader");
        if(date){D3D11_BUFFER_DESC bd{};bd.ByteWidth=16;bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;check(dev->CreateBuffer(&bd,nullptr,&extra),"date constant buffer");}
        if((graph&&instrumented)||(adaptive&&!instrumented))timing=std::make_unique<GpuTiming>(dev.Get());graph.reset();ps=candidate;dateBuffer=extra;classify(swstatic::is_static(shader.bytecode.data(),shader.bytecode.size()));
    }
    void load(const fs::path& path){load_prepared(shader_source::prepare(path,stopEvent,hdr));}
    void render(const Constants& data,int phase=-1){
        if(graph){auto* slot=timing&&phase>=0?timing->start(ctx.Get(),data.frame,phase):nullptr;
            swgraph::Frame frameData{data.w,data.h,data.z,data.t,data.dt,data.frame,{0,0}};graph->draw(frameData,vs.Get(),rt.Get(),timing.get(),slot);if(slot)timing->end(ctx.Get(),slot);
        }else{
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&data,0,0);ID3D11Buffer* b=cb.Get();ctx->PSSetConstantBuffers(0,1,&b);
        if(shared&&!dateBuffer){ID3D11Buffer* empty=nullptr;ctx->PSSetConstantBuffers(1,1,&empty);}
        if(dateBuffer){SYSTEMTIME t{};GetLocalTime(&t);float date[4]{float(t.wYear),float(t.wMonth-1),float(t.wDay),float(t.wHour*3600+t.wMinute*60+t.wSecond)+float(t.wMilliseconds)*.001f};ctx->UpdateSubresource(dateBuffer.Get(),0,nullptr,date,0,0);ID3D11Buffer* extra=dateBuffer.Get();ctx->PSSetConstantBuffers(1,1,&extra);}
        D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};ctx->RSSetViewports(1,&vp);ID3D11RenderTargetView* view=rt.Get();ctx->OMSetRenderTargets(1,&view,nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);auto* slot=timing&&phase>=0?timing->start(ctx.Get(),data.frame,phase):nullptr;ctx->Draw(3,0);if(slot)timing->end(ctx.Get(),slot);
        }
    }
    void draw(const Constants& data,int phase=-1,double* submit=nullptr,double* present=nullptr){
        auto start=submit?Clock::now():Clock::time_point{};render(data,phase);
        auto before=submit?Clock::now():Clock::time_point{};
        auto presented=swap->Present(1,0);check(presented,"Present");if(presented==S_OK)cadence.presented_ok();
        if(submit)*submit=std::chrono::duration<double,std::milli>(before-start).count();if(present)*present=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
    }
};

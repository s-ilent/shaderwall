#pragma once
// Included only by the editor; the actual renderer and graph ABI are reused.
#include "renderer.h"
namespace swpreview {
struct Preview {
    static constexpr UINT width = 320, height = 180;
    std::unique_ptr<Renderer> renderer;
    ComPtr<ID3D11ShaderResourceView> raw, image;
    ComPtr<ID3D11RenderTargetView> mapped;
    ComPtr<ID3D11PixelShader> mapper;
    ComPtr<ID3D11Query> fence;
    Clock::time_point start{}, due{}, last{};
    uint32_t frame = 0;
    bool pending = false, ended = false;
    double time = 0;
    bool hdr = false;
    Preview(ID3D11Device* dev, ID3D11DeviceContext* ctx, const shader_source::Loaded& source, bool hdrMode) : hdr(hdrMode) {
        renderer = std::make_unique<Renderer>(dev, ctx, width, height, hdr);
        renderer->load_prepared(source);
        ComPtr<ID3D11Resource> resource;
        renderer->rt->GetResource(&resource);
        check(dev->CreateShaderResourceView(resource.Get(), nullptr, &raw), "preview SRV");
        if (hdr) {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = width;
            td.Height = height;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> tex;
            check(dev->CreateTexture2D(&td, nullptr, &tex), "HDR preview display texture");
            check(dev->CreateRenderTargetView(tex.Get(), nullptr, &mapped), "HDR preview display RTV");
            check(dev->CreateShaderResourceView(tex.Get(), nullptr, &image), "HDR preview display SRV");
            auto code = compile(R"(Texture2D<float4> src:register(t0); float4 main(float4 p:SV_Position):SV_Target {float3 c=max(src.Load(int3(int2(p.xy),0)).rgb,0);c=c/(1+c);return float4(lerp(12.92*c,1.055*pow(c,1.0/2.4)-0.055,step(0.0031308,c)),1);})", "ps_5_0");
            check(dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &mapper), "HDR preview tone map");
        } else
            image = raw;
        D3D11_QUERY_DESC q{D3D11_QUERY_EVENT, 0};
        check(dev->CreateQuery(&q, &fence), "preview completion query");
        start = due = last = Clock::now();
    }
    void tick(Clock::time_point now) {
        auto* c = renderer->ctx.Get();
        if (pending) {
            auto hr = c->GetData(fence.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
            check(hr, "preview completion");
            if (hr != S_OK) return;
            pending = false;
        }
        if (now - start >= std::chrono::seconds(15)) ended = true;
        if (ended || !renderer->needs_frame() || now < due) return;
        c->ClearState();
        double dt = frame ? std::min(.25, std::chrono::duration<double>(now - last).count()) : 0;
        last = now;
        time += dt;
        renderer->render({float(width), float(height), 1, float(time), float(dt), frame, {0, 0}});
        c->OMSetRenderTargets(0, nullptr, nullptr);
        if (hdr) {
            auto* r = mapped.Get();
            c->OMSetRenderTargets(1, &r, nullptr);
            auto* s = raw.Get();
            c->PSSetShaderResources(0, 1, &s);
            c->VSSetShader(renderer->vs.Get(), nullptr, 0);
            c->PSSetShader(mapper.Get(), nullptr, 0);
            D3D11_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
            c->RSSetViewports(1, &vp);
            c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            c->Draw(3, 0);
            ID3D11ShaderResourceView* empty = nullptr;
            c->PSSetShaderResources(0, 1, &empty);
            c->OMSetRenderTargets(0, nullptr, nullptr);
        }
        c->End(fence.Get());
        pending = true;
        ++frame;
        renderer->cadence.presented_ok();
        due = now + std::chrono::milliseconds(200);
    }
};
}

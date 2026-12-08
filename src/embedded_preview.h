#pragma once
// Included only by the editor; the actual renderer and graph ABI are reused.
#include "renderer.h"
#include "renderer_ops.h"
namespace swpreview {
struct Preview {
    static constexpr UINT width = 320, height = 180;
    std::unique_ptr<Renderer> renderer;
    // The generated Image wrapper renders directly to SDR for ImGui and thumbnails.
    ComPtr<ID3D11ShaderResourceView> image;
    ComPtr<ID3D11Query> fence;
    Clock::time_point start{}, due{}, last{};
    uint32_t frame = 0;
    bool pending = false, ended = false;
    double time = 0, exposureEV = 0;
    Preview(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        renderer = std::make_unique<Renderer>(dev, ctx, width, height, false);
        ComPtr<ID3D11Resource> resource;
        renderer->rt->GetResource(&resource);
        check(dev->CreateShaderResourceView(resource.Get(), nullptr, &image), "preview SRV");
        D3D11_QUERY_DESC q{D3D11_QUERY_EVENT, 0};
        check(dev->CreateQuery(&q, &fence), "preview completion query");
    }
    Preview(ID3D11Device* dev, ID3D11DeviceContext* ctx, const shader_source::Loaded& source, const swparam::Overrides& values = {}) : Preview(dev, ctx) {
        (void)load(source, values);
    }
    bool complete() {
        if (!pending) return true;
        const auto hr = renderer->ctx->GetData(fence.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        check(hr, "preview completion");
        if (hr != S_OK) return false;
        pending = false;
        return true;
    }
    // Exposure is a renderer preference, so it survives a shader swap on this
    // surface. Reapplying it after load() re-arms the static latch.
    bool load(const shader_source::Loaded& source, const swparam::Overrides& values = {}) {
        if (!complete()) return false;
        if (source.type == shader_source::Kind::Hlsl && !source.bytecode.empty())
            renderer->load_text(source.source, values, source.bytecode);
        else
            renderer->load_prepared(source, values);
        renderer->set_exposure(exposureEV);
        frame = 0;
        time = 0;
        ended = false;
        start = due = last = Clock::now();
        return true;
    }
    void update_exposure(double ev) {
        exposureEV = ev;
        if (renderer->set_exposure(ev)) {
            start = Clock::now();
            due = start;
            ended = false;
        }
    }
    void update_parameters(const swparam::Overrides& values) {
        if (renderer->set_parameters(values)) {
            // A finished preview gets a fresh bounded window, without resetting time.
            start = Clock::now();
            due = start;
            ended = false;
        }
    }
    void tick(Clock::time_point now, swparam::Cursor cursor = {}, bool continuous = false) {
        auto* c = renderer->ctx.Get();
        if (!complete()) return;
        if (!continuous && now - start >= std::chrono::seconds(15)) ended = true;
        if (ended || !renderer->needs_frame() || now < due) return;
        c->ClearState();
        if (renderer->uses_cursor()) renderer->set_cursor(cursor);
        double dt = frame ? std::min(.25, std::chrono::duration<double>(now - last).count()) : 0;
        last = now;
        time += dt;
        renderer->render({float(width), float(height), 1, float(time), float(dt), frame, {0, 0}});
        c->OMSetRenderTargets(0, nullptr, nullptr);
        c->End(fence.Get());
        pending = true;
        ++frame;
        swops::presented_ok(*renderer);
        due = now + std::chrono::milliseconds(continuous ? 67 : 200);
    }
};
}

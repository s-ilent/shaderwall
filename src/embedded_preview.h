#pragma once
// Included only by the editor; the actual renderer and graph ABI are reused.
#include "renderer.h"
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
    double time = 0;
    Preview(ID3D11Device* dev, ID3D11DeviceContext* ctx, const shader_source::Loaded& source, const swparam::Overrides& values = {}) {
        renderer = std::make_unique<Renderer>(dev, ctx, width, height, false);
        renderer->load_prepared(source, values);
        ComPtr<ID3D11Resource> resource;
        renderer->rt->GetResource(&resource);
        check(dev->CreateShaderResourceView(resource.Get(), nullptr, &image), "preview SRV");
        D3D11_QUERY_DESC q{D3D11_QUERY_EVENT, 0};
        check(dev->CreateQuery(&q, &fence), "preview completion query");
        start = due = last = Clock::now();
    }
    void update_parameters(const swparam::Overrides& values) {
        if (renderer->set_parameters(values)) {
            // A finished preview gets a fresh bounded window, without resetting time.
            start = Clock::now();
            due = start;
            ended = false;
        }
    }
    void tick(Clock::time_point now, swparam::Cursor cursor = {}) {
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
        if (renderer->uses_cursor()) renderer->set_cursor(cursor);
        double dt = frame ? std::min(.25, std::chrono::duration<double>(now - last).count()) : 0;
        last = now;
        time += dt;
        renderer->render({float(width), float(height), 1, float(time), float(dt), frame, {0, 0}});
        c->OMSetRenderTargets(0, nullptr, nullptr);
        c->End(fence.Get());
        pending = true;
        ++frame;
        renderer->cadence.presented_ok();
        due = now + std::chrono::milliseconds(200);
    }
};
}

#pragma once
// Settings remains an SDR D3D11 ImGui consumer. Wallpaper work uses D3D12;
// no cross-API shared handle, keyed mutex or synchronous GPU wait per tick.
#include "d3d12_single.h"
#include "d3d12_shared_policy.h"
namespace swpreview {
struct Bridge {
    static constexpr UINT width = 320, height = 180;
    static std::shared_ptr<sw12::AdapterGpu> acquire(ID3D11Device* dev) {
        ComPtr<IDXGIDevice> dx;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIAdapter1> a;
        check(dev->QueryInterface(IID_PPV_ARGS(&dx)), "Preview DXGI device");
        check(dx->GetAdapter(&adapter), "Preview adapter");
        check(adapter.As(&a), "Preview adapter1");
        // The editor owns only one live hover preview. Thumbnail work may share
        // its adapter, but never its per-output shader or feedback state.
        DXGI_ADAPTER_DESC1 info{};
        check(a->GetDesc1(&info), "Preview adapter description");
        static sw12::AdapterPool<std::pair<LONG, DWORD>, sw12::AdapterGpu> pool;
        return pool.get({info.AdapterLuid.HighPart, info.AdapterLuid.LowPart}, [](const sw12::AdapterGpu& gpu) { return !gpu.poisoned && SUCCEEDED(gpu.device->GetDeviceRemovedReason()); }, [&] { return std::make_shared<sw12::AdapterGpu>(a.Get()); });
    }
    std::unique_ptr<sw12::SingleRenderer> renderer;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> image;
    Clock::time_point start{}, due{}, last{};
    uint32_t frame = 0, submitted = 0;
    bool pending = false, ended = false;
    double time = 0, exposureEV = 0;
    std::string pixels;
    Bridge(ID3D11Device* d, ID3D11DeviceContext* c) : context(c) {
        renderer = std::make_unique<sw12::SingleRenderer>(nullptr, width, height, width, height, false, swcolor::SurfaceFormat::SDR8, acquire(d), false, nullptr, true);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        std::string black(size_t(width) * height * 4, '\0');
        D3D11_SUBRESOURCE_DATA initial{black.data(), width * 4, 0};
        check(d->CreateTexture2D(&desc, &initial, &texture), "Preview bridge texture");
        check(d->CreateShaderResourceView(texture.Get(), nullptr, &image), "Preview bridge SRV");
    }
    Bridge(ID3D11Device* d, ID3D11DeviceContext* c, const shader_source::Loaded& source, const swparam::Overrides& values = {}) : Bridge(d, c) { load(source, values); }
    bool complete() {
        if (!pending) return true;
        if (!renderer->read_preview(pixels)) return false;
        context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), width * 4, 0);
        pending = false;
        ++frame;
        return true;
    }
    bool load(const shader_source::Loaded& source, const swparam::Overrides& values = {}) {
        if (!complete()) return false;
        // The hover worker already compiled native HLSL. Keep that work off
        // the UI thread; metadata is still checked against reflection here.
        if (source.type == shader_source::Kind::Hlsl && !source.bytecode.empty()) {
            auto metadata = swcolor::authored_metadata(source.source);
            renderer->install(source.bytecode, std::move(metadata.schema), values, true);
        } else
            renderer->load_prepared(source, values);
        renderer->set_exposure(exposureEV);
        frame = submitted = 0;
        time = 0;
        ended = false;
        pixels.clear();
        start = due = last = Clock::now();
        return true;
    }
    void update_exposure(double ev) {
        if (renderer->set_exposure(ev)) {
            start = due = Clock::now();
            ended = false;
        }
        exposureEV = ev;
    }
    void update_parameters(const swparam::Overrides& values) {
        if (renderer->set_parameters(values)) {
            start = due = Clock::now();
            ended = false;
        }
    }
    void tick(Clock::time_point now, swparam::Cursor cursor = {}, bool continuous = false) {
        if (!complete()) return;
        if (!continuous && now - start >= std::chrono::seconds(15)) ended = true;
        if (ended || !renderer->needs_frame() || now < due) return;
        if (renderer->uses_cursor()) renderer->set_cursor(cursor);
        const auto dt = submitted ? std::max(0., std::min(.25, std::chrono::duration<double>(now - last).count())) : 0.;
        last = now;
        time += dt;
        renderer->draw({float(width), float(height), 1, float(time), float(dt), submitted, {0, 0}});
        ++submitted;
        pending = true;
        due = now + std::chrono::milliseconds(continuous ? 67 : 200);
    }
};
}

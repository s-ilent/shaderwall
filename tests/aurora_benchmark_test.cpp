// Real GPU time for Aurora's six formations at 4K.
//
// The measurement is GPU timestamp queries around the draw, not a CPU wall
// clock, so it reflects actual shader cost rather than submission overhead. It
// reports each model and the worst case so a regression has a number to compare
// against. It refuses to report a time it did not obtain.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "authored_color.h"
#include "gpu_timing.h"
#include "native_inputs.h"
#include "native_shader.h"
#include "shader_compiler.h"
#include "shader_source.h"
#include "shader_parameters.h"
#include "utf8_path.h"

using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT W = 3840, H = 2160;
constexpr int warmup = 5, samples = 20;
struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> rtv;
    std::unique_ptr<GpuTiming> timing;
};
void make(Device& d) {
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx)))
        throw std::runtime_error("4K benchmark needs a hardware device for meaningful timing");
    D3D11_QUERY_DESC qd{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
    ComPtr<ID3D11Query> probe;
    if (FAILED(d.dev->CreateQuery(&qd, &probe))) throw std::runtime_error("4K benchmark requires timestamp query support");
    d.timing = std::make_unique<GpuTiming>(d.dev.Get());
    if (!d.timing->valid) throw std::runtime_error("4K benchmark requires valid GPU timing");
    const char vsrc[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> blob, errs;
    if (FAILED(swcompile::compile_raw(vsrc, sizeof(vsrc) - 1, "vs_5_0", blob, errs))) throw std::runtime_error("vertex compile failed");
    if (FAILED(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs)))
        throw std::runtime_error("vertex shader failed");
    D3D11_TEXTURE2D_DESC td{};
    td.Width = W;
    td.Height = H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(d.dev->CreateTexture2D(&td, nullptr, &d.target))) throw std::runtime_error("4K target failed");
    if (FAILED(d.dev->CreateRenderTargetView(d.target.Get(), nullptr, &d.rtv))) throw std::runtime_error("4K rtv failed");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: aurora_benchmark_test.exe <shader-dir>");
        const std::filesystem::path dir(swutf8::widen(argv[1]));
        std::ifstream in(dir / "aurora-space.hlsl", std::ios::binary);
        if (!in) throw std::runtime_error("cannot read aurora-space.hlsl");
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        const auto metadata = swcolor::authored_metadata(source);
        const std::string animation = swanim::declares_time(metadata.animation) ? swanim::timeDeclaration : std::string();
        const auto wrapped = std::string(swnative::header) + swnative::colorLibrary + animation + swparam::hlsl(metadata.schema) + "\n#line 1\n" + source +
            "\nfloat4 main(float4 p: SV_Position): SV_Target {\n"
            "    float4 c=float4(0,0,0,1);\n"
            "    mainImage(c,float2(p.x,iResolution.y-p.y));\n"
            "    return c;\n"
            "}\n";
        Device d;
        make(d);
        ComPtr<ID3DBlob> code, errs;
        if (FAILED(swcompile::compile_raw(wrapped.data(), wrapped.size(), "ps_5_0", code, errs))) {
            std::string text = errs ? std::string(static_cast<const char*>(errs->GetBufferPointer()), errs->GetBufferSize()) : std::string();
            throw std::runtime_error("compile failed: " + text.substr(0, 300));
        }
        ComPtr<ID3D11PixelShader> ps;
        if (FAILED(d.dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps))) throw std::runtime_error("pixel shader failed");
        const std::string bytes(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
        const auto bindings = shader_source::inspect_bindings(bytes, &metadata.schema);

        struct {
            float w, h, z, t, dt;
            unsigned frame;
            float pad[2];
        } frame{float(W), float(H), 1.f, 12.5f, 0.f, 0u, {0, 0}};
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof frame;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA init{&frame, 0, 0};
        ComPtr<ID3D11Buffer> cb;
        if (FAILED(d.dev->CreateBuffer(&bd, &init, &cb))) throw std::runtime_error("frame constants failed");
        float block[4]{12.5f, 9.25f, 0, 0};
        D3D11_BUFFER_DESC abd{};
        abd.ByteWidth = 16;
        abd.Usage = D3D11_USAGE_DEFAULT;
        abd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA ai{block, 0, 0};
        ComPtr<ID3D11Buffer> anim;
        if (FAILED(d.dev->CreateBuffer(&abd, &ai, &anim))) throw std::runtime_error("animation constants failed");
        ID3D11Buffer* cbs[8]{cb.Get(), nullptr, nullptr, nullptr, anim.Get(), nullptr, nullptr, nullptr};

        static const char* const models[] = {"Leopard", "Snow", "Curtain", "Nebula", "Solaris", "Deep"};
        double worst = 0;
        std::string worstName;
        unsigned timed = 0;
        std::cout << "Aurora 4K GPU time (ms/frame), " << samples << " samples after " << warmup << " warmup\n";
        for (int model = 0; model < 6; ++model) {
            // The worst realistic case: dense stars and the widest spread.
            swparam::Overrides values{{"model", int32_t(model)}, {"palette", int32_t(0)}, {"stars", int32_t(1)},
                {"star_boost", 2.2f}, {"spread", 1.65f}, {"glow", 1.9f}};
            swparam::NativeInputs inputs(d.dev.Get(), metadata.schema, bindings.parameters, bindings.cursor);
            (void)inputs.apply_packed(d.ctx.Get(), swparam::pack_overrides(metadata.schema, values));
            d.ctx->PSSetConstantBuffers(0, 8, cbs);
            inputs.bind(d.ctx.Get());
            D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
            d.ctx->RSSetViewports(1, &vp);
            d.ctx->OMSetRenderTargets(1, d.rtv.GetAddressOf(), nullptr);
            d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
            d.ctx->PSSetShader(ps.Get(), nullptr, 0);

            std::vector<double> times;
            for (int i = 0; i < warmup + samples; ++i) {
                auto* slot = d.timing->start(d.ctx.Get(), uint64_t(i), 0);
                if (!slot) throw std::runtime_error("no free timing slot");
                d.ctx->Draw(3, 0);
                // end() also closes the disjoint interval, so the pair is complete.
                d.timing->end(d.ctx.Get(), slot);
                // Wait for this sample before reading it, so the query is resolved
                // and the measurement is not a queueing artefact.
                double ms = -1;
                while (ms < 0) {
                    d.ctx->Flush();
                    d.timing->poll(d.ctx.Get(), [&](int, uint64_t frame, double v) {
                        if (frame == uint64_t(i) && v >= 0) ms = v;
                    });
                    if (ms < 0) Sleep(1);
                }
                if (i >= warmup) times.push_back(ms);
            }
            inputs.unbind(d.ctx.Get());
            std::sort(times.begin(), times.end());
            const double median = times[times.size() / 2];
            const double p95 = times[std::min(times.size() - 1, (times.size() * 95) / 100)];
            std::cout << "  " << models[model] << ": median=" << median << " p95=" << p95 << " ms\n";
            if (median > worst) {
                worst = median;
                worstName = models[model];
            }
            ++timed;
            if (!std::isfinite(median) || median <= 0) throw std::runtime_error("invalid GPU time reported");
        }
        if (timed != 6) throw std::runtime_error("did not time all six formations");
        // A 4K wallpaper at 60 Hz has 16.7 ms per frame. Report, do not fail: the
        // cost is a property of the artwork and the GPU, and the budget controller
        // is what adapts.
        std::cout << "worst: " << worstName << " " << worst << " ms (4K); budget at 60 Hz is 16.67 ms\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

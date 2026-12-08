// Does Aurora band on an 8-bit SDR surface?
//
// The original page applied IGN dithering after its ACES fit. ShaderWall does not
// dither the presentation, so before adding a shared presentation change this
// measures whether Aurora's gradients actually quantise into visible steps on the
// surfaces it ships to.
//
// The measure is the largest run of consecutive identical 8-bit codes along a
// scanline through a smooth gradient, sampled where the gradient is shallow. A
// gradient that spans many codes produces short runs; a visible band is a long
// run of one code while the underlying value still changes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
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
#include "color_lut_win.h"
#include "native_inputs.h"
#include "native_shader.h"
#include "shader_compiler.h"
#include "shader_source.h"
#include "shader_parameters.h"
#include "utf8_path.h"

using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT W = 1920, H = 1080;
struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Buffer> display;
    swcolor::DisplayInfo info{};
    // The HDR footer samples the host colour LUT; without it every pixel samples
    // an unbound texture and the frame reads black, which would make any banding
    // measurement meaningless.
    swcolor::DisplayLut lut;
};
void make(Device& d) {
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx)))
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx)))
            throw std::runtime_error("cannot create a device");
    const char vsrc[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> blob, errs;
    if (FAILED(swcompile::compile_raw(vsrc, sizeof(vsrc) - 1, "vs_5_0", blob, errs))) throw std::runtime_error("vertex compile failed");
    if (FAILED(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs))) throw std::runtime_error("vertex shader failed");
    D3D11_TEXTURE2D_DESC td{};
    td.Width = W;
    td.Height = H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    // The SDR 8-bit surface the desktop actually receives.
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(d.dev->CreateTexture2D(&td, nullptr, &d.target))) throw std::runtime_error("target failed");
    if (FAILED(d.dev->CreateRenderTargetView(d.target.Get(), nullptr, &d.rtv))) throw std::runtime_error("rtv failed");
    // SDR presentation, which is the surface this measurement is about.
    swcolor::DisplayDescription desc{};
    desc.mode = swcolor::Mode::SDR;
    desc.whiteNits = 80.f;
    desc.peakNits = 80.f;
    desc.validFields |= swcolor::PeakKnown | swcolor::ModeKnown;
    d.info = swcolor::shader_info(desc);
    D3D11_BUFFER_DESC db{};
    db.ByteWidth = sizeof(swcolor::DisplayInfo);
    db.Usage = D3D11_USAGE_DEFAULT;
    db.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA di{&d.info, 0, 0};
    if (FAILED(d.dev->CreateBuffer(&db, &di, &d.display))) throw std::runtime_error("display constants failed");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: aurora_banding_test.exe <shader-dir>");
        const std::filesystem::path dir(swutf8::widen(argv[1]));
        std::ifstream in(dir / "aurora-space.hlsl", std::ios::binary);
        if (!in) throw std::runtime_error("cannot read aurora-space.hlsl");
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        const auto metadata = swcolor::authored_metadata(source);
        // The production HDR wrapper is what actually reaches an SDR surface, so
        // this measures the real presentation path rather than raw radiance.
        const auto wrapped = swnative::wrap(source, metadata);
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
        swparam::NativeInputs inputs(d.dev.Get(), metadata.schema, bindings.parameters, bindings.cursor);

        // A smooth, well-lit scene: the large radial wash and central plume are
        // where Aurora's gradients are shallowest, which is where quantisation
        // would show. Zero stars isolates the smooth terms from point highlights.
        swparam::Overrides values{{"model", int32_t(0)}, {"palette", int32_t(0)}, {"stars", int32_t(2)},
            {"star_boost", 0.0f}, {"glow", 1.05f}, {"exposure", 1.0f}};
        (void)inputs.apply_packed(d.ctx.Get(), swparam::pack_overrides(metadata.schema, values));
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
        ID3D11Buffer* cbs[8]{cb.Get(), nullptr, nullptr, nullptr, anim.Get(), nullptr, nullptr, d.display.Get()};
        d.ctx->PSSetConstantBuffers(0, 8, cbs);
        inputs.bind(d.ctx.Get());
        D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
        d.ctx->RSSetViewports(1, &vp);
        d.ctx->OMSetRenderTargets(1, d.rtv.GetAddressOf(), nullptr);
        d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
        d.ctx->PSSetShader(ps.Get(), nullptr, 0);
        if (bindings.lut) d.lut.bind(d.dev.Get(), d.ctx.Get(), d.info, bindings.lutSlot);
        d.ctx->Draw(3, 0);
        if (bindings.lut) swcolor::DisplayLut::unbind(d.ctx.Get());
        inputs.unbind(d.ctx.Get());

        D3D11_TEXTURE2D_DESC sd{};
        d.target->GetDesc(&sd);
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(d.dev->CreateTexture2D(&sd, nullptr, &staging))) throw std::runtime_error("staging failed");
        d.ctx->CopyResource(staging.Get(), d.target.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(d.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map))) throw std::runtime_error("map failed");

        // Longest run of one 8-bit code along a row, and how many rows show a long
        // run. A shallow gradient with no dithering produces long runs by design.
        unsigned longest = 0, rowsWithLongRun = 0, rowsNearBlack = 0;
        for (UINT y = 0; y < H; ++y) {
            const auto* row = static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch;
            unsigned run = 1, best = 1;
            bool nearBlack = true;
            for (UINT x = 1; x < W; ++x) {
                const auto* a = row + size_t(x - 1) * 4;
                const auto* b = row + size_t(x) * 4;
                if (a[0] > 8 || a[1] > 8 || a[2] > 8) nearBlack = false;
                if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2])
                    ++run;
                else {
                    best = std::max(best, run);
                    run = 1;
                }
            }
            best = std::max(best, run);
            longest = std::max(longest, best);
            // A band is a long flat stretch inside a region that is not already
            // black, where the eye is most sensitive to stepping.
            if (best >= 64 && !nearBlack) ++rowsWithLongRun;
            if (nearBlack) ++rowsNearBlack;
        }
        d.ctx->Unmap(staging.Get(), 0);
        std::cout << "Aurora SDR banding: longest flat run=" << longest << " px, rows with a 64px+ flat run=" << rowsWithLongRun
                  << ", near-black rows=" << rowsNearBlack << " of " << H << '\n';
        // Report only: whether this needs a presentation change is a judgement
        // about visible banding, which a flat-run count alone cannot make.
        std::cout << "worst-case flat run as a fraction of width: " << double(longest) / W << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

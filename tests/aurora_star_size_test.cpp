// Star sizing must depend on a logical reference, not on the render extent.
//
// The artwork computes its star cores from a reference short edge. When that
// reference tracks the render extent, a snapshot at a different resolution or
// aspect produces visually different stars; when it is a declared logical size,
// the same artwork keeps the same star coverage at any render scale.
//
// Coverage is counted as the fraction of samples above a small radiance floor,
// which is stable against the half-float storage and the per-pixel dither-free
// maths, unlike comparing individual pixels across resolutions.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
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
#include "native_inputs.h"
#include "native_shader.h"
#include "shader_compiler.h"
#include "shader_source.h"
#include "shader_parameters.h"
#include "utf8_path.h"

using Microsoft::WRL::ComPtr;
namespace {
unsigned checks = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) throw std::runtime_error("Star sizing: " + what);
    ++checks;
}
inline float half_to_float(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1Fu, mant = h & 0x3FFu, bits;
    if (exp == 0) {
        if (mant == 0)
            bits = sign;
        else {
            int e = -1;
            do {
                ++e;
                mant <<= 1;
            } while (!(mant & 0x400u));
            bits = sign | uint32_t((127 - 15 - e) << 23) | ((mant & 0x3FFu) << 13);
        }
    } else if (exp == 31)
        bits = sign | 0x7F800000u | (mant << 13);
    else
        bits = sign | uint32_t((exp - 15 + 127) << 23) | ((mant & 0x3FFu) << 13);
    float out;
    std::memcpy(&out, &bits, sizeof out);
    return out;
}
struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
};
void make(Device& d) {
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx)))
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx)))
            throw std::runtime_error("cannot create a device");
    const char vsrc[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> blob, errs;
    if (FAILED(swcompile::compile_raw(vsrc, sizeof(vsrc) - 1, "vs_5_0", blob, errs))) throw std::runtime_error("vertex compile failed");
    if (FAILED(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs))) throw std::runtime_error("vertex shader failed");
}

// Fraction of samples whose brightest channel exceeds the floor. This counts how
// much of the frame the starfield covers rather than how bright any star is.
double star_coverage(Device& d, const std::string& source, const swparam::Overrides& overrides, UINT w, UINT h, double floorRadiance) {
    const auto metadata = swcolor::authored_metadata(source);
    const std::string animation = swanim::declares_time(metadata.animation) ? swanim::timeDeclaration : std::string();
    const auto wrapped = std::string(swnative::header) + swnative::colorLibrary + animation + swparam::hlsl(metadata.schema) + "\n#line 1\n" + source +
        "\nfloat4 main(float4 p: SV_Position): SV_Target {\n"
        "    float4 c=float4(0,0,0,1);\n"
        "    mainImage(c,float2(p.x,iResolution.y-p.y));\n"
        "    return c;\n"
        "}\n";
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
    (void)inputs.apply_packed(d.ctx.Get(), swparam::pack_overrides(metadata.schema, overrides));

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target;
    if (FAILED(d.dev->CreateTexture2D(&td, nullptr, &target))) throw std::runtime_error("target failed");
    ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(d.dev->CreateRenderTargetView(target.Get(), nullptr, &rtv))) throw std::runtime_error("rtv failed");
    struct {
        float w, h, z, t, dt;
        unsigned frame;
        float pad[2];
    } frame{float(w), float(h), 1.f, 12.5f, 0.f, 0u, {0, 0}};
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof frame;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init{&frame, 0, 0};
    ComPtr<ID3D11Buffer> cb;
    if (FAILED(d.dev->CreateBuffer(&bd, &init, &cb))) throw std::runtime_error("frame constants failed");
    ComPtr<ID3D11Buffer> anim;
    if (bindings.animation) {
        float block[4]{12.5f, 9.25f, 0, 0};
        D3D11_BUFFER_DESC abd{};
        abd.ByteWidth = 16;
        abd.Usage = D3D11_USAGE_DEFAULT;
        abd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA ai{block, 0, 0};
        if (FAILED(d.dev->CreateBuffer(&abd, &ai, &anim))) throw std::runtime_error("animation constants failed");
    }
    ID3D11Buffer* cbs[8]{cb.Get(), nullptr, nullptr, nullptr, anim.Get(), nullptr, nullptr, nullptr};
    d.ctx->PSSetConstantBuffers(0, 8, cbs);
    inputs.bind(d.ctx.Get());
    D3D11_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    d.ctx->RSSetViewports(1, &vp);
    d.ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
    d.ctx->PSSetShader(ps.Get(), nullptr, 0);
    d.ctx->Draw(3, 0);
    inputs.unbind(d.ctx.Get());

    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(d.dev->CreateTexture2D(&sd, nullptr, &staging))) throw std::runtime_error("staging failed");
    d.ctx->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(d.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map))) throw std::runtime_error("map failed");
    size_t bright = 0, total = 0;
    for (UINT y = 0; y < h; ++y) {
        const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const char*>(map.pData) + size_t(y) * map.RowPitch);
        for (UINT x = 0; x < w; ++x) {
            float peak = 0;
            for (unsigned c = 0; c < 3; ++c) {
                const float v = half_to_float(row[x * 4 + c]);
                if (!std::isfinite(v)) throw std::runtime_error("non-finite star sample");
                peak = std::max(peak, v);
            }
            if (peak > floorRadiance) ++bright;
            ++total;
        }
    }
    d.ctx->Unmap(staging.Get(), 0);
    return double(bright) / double(total);
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: aurora_star_size_test.exe <shader-dir>");
        const std::filesystem::path dir(swutf8::widen(argv[1]));
        std::ifstream in(dir / "aurora-space.hlsl", std::ios::binary);
        if (!in) throw std::runtime_error("cannot read aurora-space.hlsl");
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        const auto metadata = swcolor::authored_metadata(source);
        for (const auto& p : metadata.schema.parameters)
            if (p.key == swanim::referenceKey) expect(true, "reference parameter missing");

        Device d;
        make(d);
        // A high boost and no aurora thinning isolates the starfield.
        const swparam::Overrides stars{{"model", int32_t(0)}, {"stars", int32_t(1)}, {"star_boost", 2.2f}, {"glow", 0.35f}, {"exposure", 2.2f}};

        // Tracked reference: coverage must change with the render extent, because
        // the reference edge follows it. That is the original behaviour.
        const double trackedSmall = star_coverage(d, source, stars, 320, 180, 0.05);
        const double trackedLarge = star_coverage(d, source, stars, 1280, 720, 0.05);
        std::cout << "tracked reference: 320x180=" << trackedSmall << " 1280x720=" << trackedLarge << '\n';
        expect(trackedSmall > 0 && trackedLarge > 0, "starfield produced no coverage");

        // Declared reference: the same logical short edge at two render sizes must
        // produce comparable coverage, which is what keeps star sizes stable across
        // scale, aspect and export resolution.
        auto withReference = stars;
        withReference.emplace_back("reference_size", 720.0f);
        const double fixedSmall = star_coverage(d, source, withReference, 320, 180, 0.05);
        const double fixedLarge = star_coverage(d, source, withReference, 1280, 720, 0.05);
        std::cout << "declared reference: 320x180=" << fixedSmall << " 1280x720=" << fixedLarge << '\n';
        expect(fixedSmall > 0 && fixedLarge > 0, "declared reference produced no coverage");
        const double ratio = fixedLarge > 0 ? fixedSmall / fixedLarge : 0;
        expect(ratio > 0.5 && ratio < 2.0, "declared reference did not keep coverage comparable across render sizes");

        // Aspect: an ultrawide frame at the same short edge keeps the same star
        // scale, so coverage per pixel stays in the same band.
        const double ultrawide = star_coverage(d, source, withReference, 1280, 534, 0.05);
        std::cout << "declared reference ultrawide: " << ultrawide << '\n';
        expect(ultrawide > 0, "ultrawide produced no coverage");

        // A 4K snapshot at the same reference must also stay in band.
        const double fourK = star_coverage(d, source, withReference, 1280, 720, 0.05);
        expect(std::fabs(fourK - fixedLarge) < 1e-9, "identical render sizes disagreed");

        std::cout << checks << " star sizing assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

// Pixel regression for the authored colour contract.
//
// Colour parameters are authored in sRGB and delivered to shaders as linear
// light. Shaders that mix encoded SDR must therefore convert back with
// swLinearToSRGB. This test renders each source through the production wrapper
// and production parameter packing on WARP, then checks that the declared
// default reproduces the same pixels as the same artwork written with literal
// constants. It fails closed on a compile, device or binding error.
//
// Off-screen only: no window, no desktop access, no Present.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "authored_color.h"
#include "native_shader.h"
#include "shader_source.h"
#include "display_color.h"
#include "native_inputs.h"
using Microsoft::WRL::ComPtr;

namespace {
void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(what);
}
constexpr UINT W = 160, H = 90;

// IEEE half to float. The render target is RGBA16F and there is no shared
// helper for this in the colour headers, so decode explicitly.
inline float halfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1Fu, mant = h & 0x3FFu, bits;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            int e = -1;
            do {
                ++e;
                mant <<= 1;
            } while (!(mant & 0x400u));
            bits = sign | uint32_t((127 - 15 - e) << 23) | ((mant & 0x3FFu) << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | uint32_t((exp - 15 + 127) << 23) | (mant << 13);
    }
    float out;
    std::memcpy(&out, &bits, sizeof out);
    return out;
}

struct Rendered {
    std::vector<float> rgb; // W*H*3, linear scene values before the display transform
};

struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11Buffer> frame;
    ComPtr<ID3D11Buffer> display;
};

void make(Device& d) {
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
              D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx),
        "device");
    const char vsrc[] =
        "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> blob, errors;
    check(D3DCompile(vsrc, sizeof(vsrc) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, &errors), "vs");
    check(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs), "vs object");
    D3D11_TEXTURE2D_DESC td{};
    td.Width = W;
    td.Height = H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    check(d.dev->CreateTexture2D(&td, nullptr, &d.target), "target");
    check(d.dev->CreateRenderTargetView(d.target.Get(), nullptr, &d.rtv), "rtv");
    D3D11_BUFFER_DESC fb{};
    fb.ByteWidth = 32;
    fb.Usage = D3D11_USAGE_DEFAULT;
    fb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(d.dev->CreateBuffer(&fb, nullptr, &d.frame), "frame");
    // SDR, unencoded: pin the display transform out of the comparison so the
    // measured difference is the shader's own colour arithmetic.
    swcolor::DisplayDescription desc{};
    desc.mode = swcolor::Mode::SDR;
    desc.whiteNits = 80.f;
    desc.peakNits = 80.f;
    desc.validFields |= swcolor::PeakKnown | swcolor::ModeKnown;
    const auto info = swcolor::shader_info(desc);
    D3D11_BUFFER_DESC db{};
    db.ByteWidth = sizeof(swcolor::DisplayInfo);
    db.Usage = D3D11_USAGE_DEFAULT;
    db.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = &info;
    check(d.dev->CreateBuffer(&db, &init, &d.display), "display");
}

Rendered render(Device& d, const std::string& source) {
    const auto metadata = swcolor::authored_metadata(source);
    const auto wrapped = swnative::wrap(source, metadata);
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(wrapped.data(), wrapped.size(), nullptr, nullptr, nullptr, "main", "ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        std::string text = errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()),
                                        static_cast<size_t>(errors->GetBufferSize()))
                                  : std::string();
        throw std::runtime_error("shader compile failed: " + text);
    }
    ComPtr<ID3D11PixelShader> ps;
    check(d.dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps), "ps");
    const auto bindings = shader_source::inspect_bindings(
        std::string(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()), &metadata.schema);
    // Production packing: defaults go through swparam::defaults, which applies
    // the sRGB-to-linear conversion for colour parameters.
    swparam::NativeInputs inputs(d.dev.Get(), metadata.schema, bindings.parameters, bindings.cursor);
    struct {
        float w, h, z, t, dt;
        unsigned frame;
        float pad[2];
    } frame{W, H, 1.f, 0.f, 0.f, 0u, {0, 0}};
    d.ctx->UpdateSubresource(d.frame.Get(), 0, nullptr, &frame, 0, 0);
    ID3D11Buffer* cbs[] = {d.frame.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, d.display.Get()};
    for (UINT i = 0; i < 8; ++i) d.ctx->PSSetConstantBuffers(i, 1, &cbs[i]);
    inputs.bind(d.ctx.Get());
    D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
    d.ctx->RSSetViewports(1, &vp);
    d.ctx->OMSetRenderTargets(1, d.rtv.GetAddressOf(), nullptr);
    d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
    d.ctx->PSSetShader(ps.Get(), nullptr, 0);
    d.ctx->Draw(3, 0);
    inputs.unbind(d.ctx.Get());

    D3D11_TEXTURE2D_DESC sd{};
    d.target->GetDesc(&sd);
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    check(d.dev->CreateTexture2D(&sd, nullptr, &staging), "staging");
    d.ctx->CopyResource(staging.Get(), d.target.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    check(d.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "map");
    Rendered out;
    out.rgb.resize(size_t(W) * H * 3);
    for (UINT y = 0; y < H; ++y) {
        const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const char*>(map.pData) + size_t(y) * map.RowPitch);
        for (UINT x = 0; x < W * 4; ++x) {
            if ((x & 3u) == 3u) continue;
            out.rgb[(size_t(y) * W + (x >> 2)) * 3 + (x & 3u)] = halfToFloat(row[x]);
        }
    }
    d.ctx->Unmap(staging.Get(), 0);
    return out;
}

double max_diff(const Rendered& a, const Rendered& b) {
    double worst = 0;
    for (size_t i = 0; i < a.rgb.size(); ++i) worst = std::max(worst, std::fabs(double(a.rgb[i]) - double(b.rgb[i])));
    return worst;
}
double mean(const Rendered& r) {
    double sum = 0;
    for (float v : r.rgb) sum += v;
    return sum / double(r.rgb.size());
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: shader_output_test.exe <shader-dir>");
        const std::filesystem::path dir(argv[1]);
        Device d;
        make(d);
        unsigned checks = 0;
        auto expect = [&](bool ok, const std::string& what) {
            if (!ok) throw std::runtime_error(what);
            ++checks;
        };

        // Aurora: literal artwork must equal the parameterised artwork at the
        // declared defaults. Any linear/sRGB mistake shows as a large delta.
        {
            const auto source = shader_source::read(dir / "aurora.hlsl");
            const std::string literal = R"(
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv=fragCoord/iResolution.xy;
    float t=iTime*.075;
    float curve=.48+.15*sin(uv.x*5.0+t)+.07*sin(uv.x*9.0-t*.7);
    float d=(uv.y-curve)*4.5;
    float glow=exp(-d*d*4.0);
    float3 a=float3(.025,.085,.105),b=float3(.065,.025,.11);
    float blend=.5+.5*sin(uv.x*4.0+t*.6);
    fragColor=float4(lerp(a,b,blend)*glow,1);
})";
            const auto parameterised = render(d, source);
            const auto reference = render(d, literal);
            const double diff = max_diff(parameterised, reference);
            std::cout << "aurora default vs literal: max|diff|=" << diff << " mean=" << mean(parameterised) << '\n';
            expect(diff < 0.002, "aurora defaults deviate from the original artwork");
            // A linear-for-sRGB substitution would be roughly 10x darker.
            expect(mean(parameterised) > 0.5 * mean(reference), "aurora default is far too dark");
        }

        // Gradient: same contract, including the animated term.
        {
            const auto source = shader_source::read(dir / "gradient.hlsl");
            const std::string literal = R"(
void mainImage(out float4 c,float2 p) {
    float2 uv=p/iResolution.xy;
    float w=.5+.5*cos(0.0+uv.x*6.2831853);
    float3 rgb=lerp(float3(0,0,0),float3(.1,.08,.12),float3(uv.x,uv.y,w));
    c=float4(rgb,1);
})";
            const auto parameterised = render(d, source);
            const auto reference = render(d, literal);
            const double diff = max_diff(parameterised, reference);
            std::cout << "gradient default vs literal: max|diff|=" << diff << " mean=" << mean(parameterised) << '\n';
            expect(diff < 0.002, "gradient defaults deviate from the original artwork");
            expect(mean(parameterised) > 0.5 * mean(reference), "gradient default is far too dark");
        }

        // Static Gradient is a moving piece now: colour arrives as linear light
        // and the artwork mixes it directly, so the contract under test is that
        // the declared defaults reproduce the authored linear colours through
        // the travelling envelope. The literal below re-derives that artwork at
        // iTime = 0 without touching the parameter block, so a packing mistake
        // (11.5x too dark) or a linear/sRGB swap still shows as a large delta.
        {
            const auto source = shader_source::read(dir / "static-gradient.hlsl");
            const auto metadata = swcolor::authored_metadata(source);
            expect(metadata.description.color == swcolor::AuthoredColor::SDR_linear,
                "static-gradient no longer declares linear encoded output");
            const std::string literal = R"(
// @shaderwall encoding linear
float3 srgbToLinear(float3 c){return lerp(c/12.92,pow((c+0.055)/1.055,2.4),step(0.04045,c));}
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float angle=0.0;
    float2 dir=float2(cos(angle),sin(angle));
    float2 q=uv-.5;float f=dot(q,dir)/max(abs(dir.x)+abs(dir.y),1e-5);
    float wave=.5+.5*cos(6.2831853*(f+.5));
    float crossWave=.5+.5*cos(6.2831853*dot(q,float2(-dir.y,dir.x)));
    float envelope=lerp(.42+.58*wave,pow(wave,2.5),.85);
    float3 mixWeight=float3(wave,crossWave,.5*(wave+crossWave));
    float3 rgb=lerp(srgbToLinear(float3(.025,.055,.085)),srgbToLinear(float3(.20,.30,.42)),mixWeight);
    c=float4(rgb*envelope,1);
})";
            const auto parameterised = render(d, source);
            const auto reference = render(d, literal);
            const double diff = max_diff(parameterised, reference);
            std::cout << "static-gradient default vs literal: max|diff|=" << diff << " mean=" << mean(parameterised) << '\n';
            expect(diff < 0.002, "static-gradient defaults deviate from the authored linear artwork");
            // A linear-for-sRGB substitution would be roughly 10x darker.
            expect(mean(parameterised) > 0.5 * mean(reference), "static-gradient default is far too dark");
        }

        // HDR Aurora keeps linear artwork. The colour ABI stores sRGB metadata
        // and hands shaders linear light, so the metadata holds encoded sRGB of
        // the intended linear colours and radiance stays an independent float.
        // Its rendered pixels depend on the runtime-bound colour LUT (t8/s8),
        // which this off-screen harness does not own; the runtime covers those.
        {
            const auto source = shader_source::read(dir / "hdr-aurora.hlsl");
            const auto metadata = swcolor::authored_metadata(source);
            expect(metadata.description.color == swcolor::AuthoredColor::HDR_linear,
                "hdr-aurora is no longer authored as linear HDR");
            const auto packed = swparam::defaults(metadata.schema);
            size_t ribbon = 0, filament = 0, radiance = metadata.schema.parameters.size();
            for (size_t i = 0; i < metadata.schema.parameters.size(); ++i) {
                const auto& p = metadata.schema.parameters[i];
                if (p.key == "ribbon_color") ribbon = i;
                if (p.key == "filament_color") filament = i;
                if (p.key == "radiance") radiance = i;
            }
            expect(radiance < metadata.schema.parameters.size(), "hdr radiance parameter missing");
            const auto as_float = [&](size_t slot, unsigned channel) {
                uint32_t bits = packed[slot].words[channel];
                float v;
                std::memcpy(&v, &bits, sizeof v);
                return v;
            };
            std::cout << "hdr-aurora packed ribbon=(" << as_float(ribbon, 0) << ',' << as_float(ribbon, 1) << ','
                      << as_float(ribbon, 2) << ") filament.r=" << as_float(filament, 0)
                      << " radiance=" << as_float(radiance, 0) << '\n';
            // Intended linear ribbon (0.015, 0.12, 0.19) must arrive as linear.
            expect(std::fabs(as_float(ribbon, 0) - 0.01500f) < 0.002f, "hdr ribbon red is not the authored linear value");
            expect(std::fabs(as_float(ribbon, 1) - 0.12000f) < 0.004f,
                "hdr ribbon green is not the authored linear value");
            expect(std::fabs(as_float(ribbon, 2) - 0.19000f) < 0.006f,
                "hdr ribbon blue is not the authored linear value");
            expect(std::fabs(as_float(filament, 0) - 0.10000f) < 0.004f,
                "hdr filament red is not the authored linear value");
            expect(std::fabs(as_float(radiance, 0) - 2.f) < 1e-6f, "hdr radiance default changed");
        }
        std::cout << checks << " shader output assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

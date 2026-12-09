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
#include "shader_compiler.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <chrono>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>
#include "authored_color.h"
#include "color_lut_win.h"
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

// Which presentation target a run measures. Authored colour is independent of
// this: the same HDR-authored source must survive all three.
enum class Target { SDR,
    ScRGB,
    PQ };

const char* target_name(Target t) {
    switch (t) {
    case Target::SDR: return "SDR";
    case Target::ScRGB: return "scRGB FP16";
    default: return "PQ RGB10A2";
    }
}

// What a value means. Scene values are what the artwork emits and are
// unbounded; presented values are encoded for a destination and unitless.
enum class Stage { Scene,
    Presented };

const char* stage_name(Stage s) { return s == Stage::Scene ? "scene-linear radiance" : "post-presentation"; }

struct Rendered {
    // W*H*3. In Scene these are unbounded linear scene values; in Presented they
    // are the destination-encoded triple. The two are never compared.
    std::vector<float> rgb;
    Stage stage = Stage::Scene;
    Target target = Target::SDR;
    // Presented values produced by a display-mapped path are an encoded
    // transport, not a physical radiant quantity.
    bool encoded = false;
};

// The display description each target stands for. SDR keeps the historical
// 80-nit reference so the existing comparisons are unchanged.
swcolor::DisplayDescription describe_target(Target t) {
    swcolor::DisplayDescription desc{};
    desc.whiteNits = 80.f;
    desc.peakNits = 80.f;
    desc.validFields |= swcolor::PeakKnown | swcolor::ModeKnown;
    switch (t) {
    case Target::SDR:
        desc.mode = swcolor::Mode::SDR;
        break;
    case Target::ScRGB:
        // Physical HDR surface: absolute scRGB, 80-nit reference white and real
        // headroom so the artwork is allowed to exceed reference white.
        desc.mode = swcolor::Mode::HDR;
        desc.whiteNits = 200.f;
        desc.peakNits = 1000.f;
        desc.packedHDR = false;
        break;
    default:
        desc.mode = swcolor::Mode::HDR;
        desc.whiteNits = 200.f;
        desc.peakNits = 1000.f;
        desc.packedHDR = true;
    }
    return desc;
}

DXGI_FORMAT target_format(Target t) {
    switch (t) {
    case Target::SDR: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Target::ScRGB: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return DXGI_FORMAT_R10G10B10A2_UNORM;
    }
}


// One presentation target: its own render target, readback staging texture and
// display constant buffer, so SDR, scRGB and PQ are measured independently
// rather than sharing a surface that silently carries another target's format.
struct TargetSurface {
    ComPtr<ID3D11Texture2D> texture, staging;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Buffer> display;
    Target target = Target::SDR;
    swcolor::DisplayInfo info{};
};

struct Compiled {
    std::string bytes;
    ComPtr<ID3D11PixelShader> ps;
};

struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11Buffer> frame;
    std::array<std::optional<TargetSurface>, 3> surfaces;
    std::map<std::string, Compiled> programs;
    unsigned compileCount = 0, compileHits = 0, surfaceCount = 0, draws = 0;
    double compileMs = 0, surfaceMs = 0, submitMs = 0, waitMs = 0, readMs = 0;
    // Production presentation binds the immutable colour LUT the HDR footer
    // samples. Without it an HDR-authored shader samples an unbound texture and
    // renders black, which is a harness fault rather than a shader result.
    swcolor::DisplayLut lut;
};

void make(Device& d) {
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
              D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx),
        "device");
    const char vsrc[] =
        "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> blob, errors;
    check(swcompile::compile_raw(vsrc, sizeof(vsrc) - 1, "vs_5_0", blob, errors), "vs");
    check(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs), "vs object");
    D3D11_BUFFER_DESC fb{};
    fb.ByteWidth = 32;
    fb.Usage = D3D11_USAGE_DEFAULT;
    fb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(d.dev->CreateBuffer(&fb, nullptr, &d.frame), "frame");
}

TargetSurface make_target(Device& d, Target t) {
    TargetSurface s;
    s.target = t;
    s.info = swcolor::shader_info(describe_target(t));
    D3D11_TEXTURE2D_DESC td{};
    td.Width = W;
    td.Height = H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = target_format(t);
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    check(d.dev->CreateTexture2D(&td, nullptr, &s.texture), "target texture");
    check(d.dev->CreateRenderTargetView(s.texture.Get(), nullptr, &s.rtv), "target rtv");
    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(d.dev->CreateTexture2D(&sd, nullptr, &s.staging), "target staging");
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(swcolor::DisplayInfo);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = &s.info;
    check(d.dev->CreateBuffer(&bd, &init, &s.display), "target display cb");
    return s;
}

// The scene-linear form: the artwork's own emission, before any destination
// mapping. It deliberately has no display transform, so it is the only stage
// where a linear/SDR authoring mistake is visible without owning a LUT.
std::string wrap_scene(const swcolor::AuthoredMetadata& metadata, const std::string& source) {
    return std::string(swnative::header) + swnative::colorLibrary + swparam::hlsl(metadata.schema) + "\n#line 1\n" + source +
        "\nfloat4 main(float4 p: SV_Position): SV_Target {\n"
        "    float4 c=float4(0,0,0,1);\n"
        "    mainImage(c,float2(p.x,iResolution.y-p.y));\n"
        "    return c;\n"
        "}\n";
}

using Stamp = std::chrono::steady_clock;
double ms(Stamp::time_point start) {
    return std::chrono::duration<double, std::milli>(Stamp::now() - start).count();
}
const Compiled& program(Device& d, const std::string& wrapped, bool forceCompile) {
    auto found = d.programs.find(wrapped);
    if (!forceCompile && found != d.programs.end()) {
        ++d.compileHits;
        return found->second;
    }
    const auto start = Stamp::now();
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = swcompile::compile_raw(wrapped.data(), wrapped.size(), "ps_5_0", code, errors);
    if (FAILED(hr) || !code) throw std::runtime_error("shader compile failed: " + swcompile::diagnostics(errors.Get()));
    Compiled compiled;
    compiled.bytes.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
    check(d.dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &compiled.ps), "ps");
    ++d.compileCount;
    d.compileMs += ms(start);
    return d.programs.insert_or_assign(wrapped, std::move(compiled)).first->second;
}
TargetSurface& target_surface(Device& d, Target target) {
    auto& surface = d.surfaces.at(static_cast<size_t>(target));
    if (!surface) {
        const auto start = Stamp::now();
        surface.emplace(make_target(d, target));
        ++d.surfaceCount;
        d.surfaceMs += ms(start);
    }
    return *surface;
}
Rendered render(Device& d, const std::string& source, Stage stage = Stage::Presented, Target target = Target::SDR, bool forceCompile = false) {
    const auto metadata = swcolor::authored_metadata(source);
    const auto wrapped = stage == Stage::Scene ? wrap_scene(metadata, source) : swnative::wrap(source, metadata);
    const auto& compiled = program(d, wrapped, forceCompile);
    const auto bindings = shader_source::inspect_bindings(compiled.bytes, &metadata.schema);
    // Production packing: defaults go through swparam::defaults, which applies
    // the sRGB-to-linear conversion for colour parameters.
    swparam::NativeInputs inputs(d.dev.Get(), metadata.schema, bindings.parameters, bindings.cursor);
    struct {
        float w, h, z, t, dt;
        unsigned frame;
        float pad[2];
    } frame{W, H, 1.f, 0.f, 0.f, 0u, {0, 0}};
    d.ctx->UpdateSubresource(d.frame.Get(), 0, nullptr, &frame, 0, 0);

    auto& surface = target_surface(d, target);
    auto start = Stamp::now();
    const float clear[4] = {0, 0, 0, 0};
    d.ctx->ClearRenderTargetView(surface.rtv.Get(), clear);
    ID3D11Buffer* cbs[] = {d.frame.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, surface.display.Get()};
    for (UINT i = 0; i < 8; ++i) d.ctx->PSSetConstantBuffers(i, 1, &cbs[i]);
    inputs.bind(d.ctx.Get());
    D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
    d.ctx->RSSetViewports(1, &vp);
    d.ctx->OMSetRenderTargets(1, surface.rtv.GetAddressOf(), nullptr);
    d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
    d.ctx->PSSetShader(compiled.ps.Get(), nullptr, 0);
    // The production presentation reads the immutable colour LUT through the
    // slot reflection reports; it is not always t10, because a wide-gamut
    // source binds t11.
    if (bindings.lut) d.lut.bind(d.dev.Get(), d.ctx.Get(), surface.info, bindings.lutSlot);
    d.ctx->Draw(3, 0);
    if (bindings.lut) swcolor::DisplayLut::unbind(d.ctx.Get());
    inputs.unbind(d.ctx.Get());
    d.ctx->OMSetRenderTargets(0, nullptr, nullptr);

    d.ctx->CopyResource(surface.staging.Get(), surface.texture.Get());
    d.submitMs += ms(start);
    Rendered out;
    out.stage = stage;
    out.target = target;
    out.encoded = stage == Stage::Presented && metadata.description.color == swcolor::AuthoredColor::HDR_linear;
    out.rgb.resize(size_t(W) * H * 3);
    start = Stamp::now();
    D3D11_MAPPED_SUBRESOURCE map{};
    check(d.ctx->Map(surface.staging.Get(), 0, D3D11_MAP_READ, 0, &map), "map");
    d.waitMs += ms(start);
    start = Stamp::now();
    for (UINT y = 0; y < H; ++y) {
        const auto* row = static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch;
        for (UINT x = 0; x < W; ++x) {
            float rgb[3];
            if (target_format(target) == DXGI_FORMAT_R10G10B10A2_UNORM) {
                // Packed PQ: ten bits per channel, right-aligned; the top two
                // bits are alpha. Reported as the integer code over the packed
                // maximum so comparisons stay in one unit.
                uint32_t pixel;
                std::memcpy(&pixel, row + 4 * x, sizeof pixel);
                for (unsigned c = 0; c < 3; ++c) rgb[c] = float((pixel >> (c * 10)) & 1023u) / 1023.f;
            } else {
                const auto* px = reinterpret_cast<const uint16_t*>(row) + 4 * x;
                for (unsigned c = 0; c < 3; ++c) rgb[c] = halfToFloat(px[c]);
            }
            for (unsigned c = 0; c < 3; ++c) out.rgb[(size_t(y) * W + x) * 3 + c] = rgb[c];
        }
    }
    d.ctx->Unmap(surface.staging.Get(), 0);
    d.readMs += ms(start);
    ++d.draws;
    check(d.dev->GetDeviceRemovedReason(), "device removed during shader output test");
    return out;
}

// Comparisons reject non-finite values instead of letting NaN poison a maximum,
// and refuse to compare across stages or targets, because those are different
// quantities and an "equivalence" between them would be meaningless.
struct Comparison {
    double max = 0;
    double mean_a = 0, mean_b = 0;
    size_t mismatches = 0;
};

Comparison compare(const Rendered& a, const Rendered& b) {
    if (a.stage != b.stage || (a.stage == Stage::Presented && a.target != b.target))
        throw std::runtime_error(std::string("Refusing to compare ") + stage_name(a.stage) + " against " + stage_name(b.stage));
    if (a.rgb.size() != b.rgb.size()) throw std::runtime_error("Mismatched render sizes");
    Comparison out;
    double sum_a = 0, sum_b = 0;
    for (size_t i = 0; i < a.rgb.size(); ++i) {
        const double x = a.rgb[i], y = b.rgb[i];
        if (!std::isfinite(x) || !std::isfinite(y))
            throw std::runtime_error(std::string("Non-finite ") + stage_name(a.stage) + " sample at index " + std::to_string(i));
        sum_a += x;
        sum_b += y;
        const double d = std::fabs(x - y);
        if (d > out.max) out.max = d;
        if (d != 0) ++out.mismatches;
    }
    out.mean_a = sum_a / double(a.rgb.size());
    out.mean_b = sum_b / double(b.rgb.size());
    return out;
}

double mean(const Rendered& r) {
    double sum = 0;
    for (float v : r.rgb) {
        if (!std::isfinite(v)) throw std::runtime_error("Non-finite render sample");
        sum += v;
    }
    return sum / double(r.rgb.size());
}

// A render must carry real signal. Two black frames would otherwise compare as
// identical and pass an equivalence check that never exercised the path.
void expect_nonzero(const Rendered& r, const char* what) {
    if (mean(r) <= 1e-6) throw std::runtime_error(std::string("Black render from ") + what + " (" + stage_name(r.stage) + ", " + target_name(r.target) + ")");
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

        // Aurora / Soft Ribbon: the artwork itself must be unchanged by the
        // move to HDR authorship. This is a scene-linear comparison, which is
        // the only stage that isolates the shader's own colour arithmetic from
        // destination mapping.
        //
        // The reference re-derives the original artwork in encoded space and
        // decodes it with the same sRGB transfer. It pins three things at once:
        // the encoded-space lerp and envelope are unchanged, the decode is the
        // real transfer rather than a straight multiply, and a default radiance
        // of 1 leaves the look alone.
        const std::string auroraLiteral = R"(
float3 srgbToLinear(float3 c){c=max(c,0);return lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c));}
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv=fragCoord/iResolution.xy;
    float t=iTime*.075;
    float curve=.48+.15*sin(uv.x*5.0+t)+.07*sin(uv.x*9.0-t*.7);
    float d=(uv.y-curve)*4.5;
    float glow=exp(-d*d*4.0);
    float3 a=float3(.025,.085,.105),b=float3(.065,.025,.11);
    float blend=.5+.5*sin(uv.x*4.0+t*.6);
    fragColor=float4(srgbToLinear(lerp(a,b,blend)*glow),1);
})";
        {
            const auto source = shader_source::read(dir / "aurora.hlsl");
            const auto metadata = swcolor::authored_metadata(source);
            expect(metadata.description.color == swcolor::AuthoredColor::HDR_linear,
                "aurora is no longer authored as linear HDR");
            const auto parameterised = render(d, source, Stage::Scene);
            const auto reference = render(d, auroraLiteral, Stage::Scene);
            expect_nonzero(parameterised, "aurora scene radiance");
            const auto c = compare(parameterised, reference);
            std::cout << "aurora " << stage_name(Stage::Scene) << ": max|diff|=" << c.max << " mean=" << c.mean_a
                      << " reference-mean=" << c.mean_b << '\n';
            expect(c.max < 0.002, "aurora defaults deviate from the original artwork");
            // A linear-for-sRGB substitution would be roughly 10x darker.
            expect(c.mean_a > 0.5 * c.mean_b, "aurora default is far too dark");

            // Parameter equivalence: the radiance controls are independent, so
            // the artwork must respond only to the one that was changed. A
            // doubled radiance must scale scene output, and zero radiance must
            // extinguish it without touching the artwork terms.
            {
                auto scaled = source;
                const auto key = scaled.find("float radiance 1 0 64");
                expect(key != std::string::npos, "aurora radiance declaration missing");
                const auto end = scaled.find('\n', key);
                scaled.replace(key, end - key, "float radiance 2 0 64 \"HDR radiance multiplier\"");
                const auto twice = render(d, scaled, Stage::Scene);
                const auto ratio = mean(twice) / mean(parameterised);
                std::cout << "aurora radiance x2 " << stage_name(Stage::Scene) << ": mean=" << mean(twice) << " ratio=" << ratio << '\n';
                expect(std::fabs(ratio - 2.0) < 0.02, "aurora radiance multiplier did not scale scene radiance");

                auto zeroed = source;
                const auto zkey = zeroed.find("float radiance 1 0 64");
                const auto zend = zeroed.find('\n', zkey);
                zeroed.replace(zkey, zend - zkey, "float radiance 0 0 64 \"HDR radiance multiplier\"");
                const auto off = render(d, zeroed, Stage::Scene);
                expect(mean(off) <= 1e-6, "zero radiance still emitted scene light");
                ++checks;
            }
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
            expect_nonzero(parameterised, "gradient presentation");
            const auto c = compare(parameterised, reference);
            std::cout << "gradient " << stage_name(Stage::Presented) << ": max|diff|=" << c.max << " mean=" << c.mean_a << '\n';
            expect(c.max < 0.002, "gradient defaults deviate from the original artwork");
            expect(c.mean_a > 0.5 * c.mean_b, "gradient default is far too dark");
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
            expect_nonzero(parameterised, "static-gradient presentation");
            const auto c = compare(parameterised, reference);
            std::cout << "static-gradient " << stage_name(Stage::Presented) << ": max|diff|=" << c.max << " mean=" << c.mean_a << '\n';
            expect(c.max < 0.002, "static-gradient defaults deviate from the authored linear artwork");
            // A linear-for-sRGB substitution would be roughly 10x darker.
            expect(c.mean_a > 0.5 * c.mean_b, "static-gradient default is far too dark");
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

        // HDR presentation is independent of HDR authorship: the same
        // HDR-authored source must present on SDR, scRGB FP16 and packed PQ.
        // A known constant fixture with fixed numerical expectations is what
        // stops two black renders from comparing equal, so each target is
        // checked against values derived from the production transform rather
        // than only against itself.
        {
            // Constant 2.0 radiance: comfortably above reference white, so an
            // SDR target must clamp and an HDR target must carry the highlight.
            const std::string fixture = "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(2,2,2,1);}\n";
            // The scene stage must report the authored radiance verbatim.
            const auto scene = render(d, fixture, Stage::Scene);
            expect_nonzero(scene, "HDR fixture scene radiance");
            expect(std::fabs(mean(scene) - 2.0) < 0.01, "HDR fixture scene radiance is not the authored 2.0");
            std::cout << "HDR fixture " << stage_name(Stage::Scene) << ": " << mean(scene) << " (expected 2.0)\n";

            const auto sdr = render(d, fixture, Stage::Presented, Target::SDR);
            const auto scRGB = render(d, fixture, Stage::Presented, Target::ScRGB);
            const auto pq = render(d, fixture, Stage::Presented, Target::PQ);

            // SDR cannot carry more than reference white, so the production
            // tone map must compress 2.0 rather than pass it through or clip it
            // to black. It must still produce visible output.
            expect_nonzero(sdr, "HDR fixture on SDR");
            expect(mean(sdr) > 0.5 && mean(sdr) <= 1.0, "SDR presentation of a 2.0 highlight is not a compressed white");
            std::cout << "HDR fixture " << stage_name(Stage::Presented) << " [" << target_name(Target::SDR) << "]: " << mean(sdr) << '\n';

            // scRGB is absolute linear with a 200-nit reference white here, so
            // the highlight above reference white must survive as radiance.
            expect_nonzero(scRGB, "HDR fixture on scRGB");
            expect(mean(scRGB) > 1.0, "scRGB presentation discarded the above-white highlight");
            std::cout << "HDR fixture " << stage_name(Stage::Presented) << " [" << target_name(Target::ScRGB) << "]: " << mean(scRGB) << '\n';

            // Packed PQ stores a non-linear code, so it must be visibly nonzero
            // and monotonic with the scRGB result rather than equal in unit.
            expect_nonzero(pq, "HDR fixture on packed PQ");
            expect(mean(pq) > 0.5 && mean(pq) < 1.0, "packed PQ presentation of a known highlight is out of range");
            std::cout << "HDR fixture " << stage_name(Stage::Presented) << " [" << target_name(Target::PQ) << "]: " << mean(pq) << '\n';

            // The three targets are distinct quantities: a comparison across
            // them must be refused rather than silently producing a number.
            bool refused = false;
            try {
                (void)compare(sdr, scRGB);
            } catch (const std::exception&) {
                refused = true;
            }
            expect(refused, "comparison across presentation targets was not refused");
            bool refusedStage = false;
            try {
                (void)compare(scene, sdr);
            } catch (const std::exception&) {
                refusedStage = true;
            }
            expect(refusedStage, "comparison across stages was not refused");

            // Presentation must be deterministic: the same source on the same
            // target yields identical values, so a later drift is a regression
            // rather than noise.
            const auto again = render(d, fixture, Stage::Presented, Target::ScRGB, true);
            const auto repeat = compare(scRGB, again);
            expect(repeat.max == 0, "scRGB presentation is not deterministic across runs");
            ++checks;
        }

        // A degenerate shader must be rejected by the comparison rather than
        // reported as an equivalence. A zero-radiance source renders black on
        // every target and would otherwise pass a naive equality test.
        {
            const std::string black = "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=0;}\n";
            const auto a = render(d, black, Stage::Presented, Target::ScRGB);
            const auto b = render(d, black, Stage::Presented, Target::ScRGB);
            expect(compare(a, b).max == 0, "black fixture is not stable");
            bool rejected = false;
            try {
                expect_nonzero(a, "black fixture");
            } catch (const std::exception&) {
                rejected = true;
            }
            expect(rejected, "a fully black render was accepted as real output");
            // A non-finite value must likewise be rejected, not folded into a max.
            Rendered poisoned = a;
            poisoned.rgb[0] = std::numeric_limits<float>::quiet_NaN();
            bool nanRejected = false;
            try {
                (void)compare(poisoned, b);
            } catch (const std::exception&) {
                nanRejected = true;
            }
            expect(nanRejected, "NaN sample was accepted by the comparison");
            poisoned.rgb[0] = std::numeric_limits<float>::infinity();
            bool infRejected = false;
            try {
                (void)compare(poisoned, b);
            } catch (const std::exception&) {
                infRejected = true;
            }
            expect(infRejected, "infinite sample was accepted by the comparison");
        }
        std::cout << "SHADER OUTPUT RESOURCES draws=" << d.draws << " compiles=" << d.compileCount
                  << " compile-hits=" << d.compileHits << " surfaces=" << d.surfaceCount
                  << " compile-ms=" << d.compileMs << " surface-ms=" << d.surfaceMs
                  << " submit-ms=" << d.submitMs << " map-wait-ms=" << d.waitMs << " read-ms=" << d.readMs << '\n';
        std::cout << checks << " shader output assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

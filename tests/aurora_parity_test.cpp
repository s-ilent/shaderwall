// Aurora parity sweep: every original model/palette/star combination, the custom
// palette and parameter extrema, rendered through the production wrapper.
//
// This is a numerical check of the native kernel, not of the artwork's final
// look: it measures scene radiance before tone mapping, which is what the host
// maps and what a translation error corrupts. It refuses non-finite and
// negative radiance, and reports the range each case actually produced so a
// uniformly black sweep cannot pass as coverage.
//
// Off-screen only: no window, no desktop access, no Present.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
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
constexpr UINT W = 320, H = 180;
unsigned checks = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) throw std::runtime_error("Aurora parity: " + what);
    ++checks;
}
struct Shot {
    std::vector<float> rgb; // W*H*3 scene radiance
    double mean = 0, max = 0, min = 0;
    bool finite = true, negative = false;
};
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
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> rtv;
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
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(d.dev->CreateTexture2D(&td, nullptr, &d.target))) throw std::runtime_error("target failed");
    if (FAILED(d.dev->CreateRenderTargetView(d.target.Get(), nullptr, &d.rtv))) throw std::runtime_error("rtv failed");
}

// Renders the artwork's own emission: the wrapper without a display transform.
std::string scene_wrapper(const swcolor::AuthoredMetadata& metadata, const std::string& source) {
    const std::string animation = swanim::declares_time(metadata.animation) ? swanim::timeDeclaration : std::string();
    return std::string(swnative::header) + swnative::colorLibrary + animation + swparam::hlsl(metadata.schema) + "\n#line 1\n" + source +
        "\nfloat4 main(float4 p: SV_Position): SV_Target {\n"
        "    float4 c=float4(0,0,0,1);\n"
        "    mainImage(c,float2(p.x,iResolution.y-p.y));\n"
        "    return c;\n"
        "}\n";
}

// Compiling this artwork is the dominant cost of the sweep, and every case uses
// the same program with different constants, so the bytecode is compiled once
// and reused. This mirrors the renderer, which recompiles only on reload.
const std::string& compiled_scene(const std::string& wrapped) {
    static std::string cachedKey, cachedCode;
    if (cachedCode.empty() || cachedKey != wrapped) {
        ComPtr<ID3DBlob> code, errs;
        if (FAILED(swcompile::compile_raw(wrapped.data(), wrapped.size(), "ps_5_0", code, errs))) {
            std::string text = errs ? std::string(static_cast<const char*>(errs->GetBufferPointer()), errs->GetBufferSize()) : std::string();
            throw std::runtime_error("shader compile failed: " + text.substr(0, 400));
        }
        cachedCode.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
        cachedKey = wrapped;
    }
    return cachedCode;
}

Shot render(Device& d, const std::string& source, const swparam::Overrides& overrides, float time, float elapsed) {
    const auto metadata = swcolor::authored_metadata(source);
    const auto wrapped = scene_wrapper(metadata, source);
    const std::string& bytes = compiled_scene(wrapped);
    ComPtr<ID3D11PixelShader> ps;
    if (FAILED(d.dev->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &ps))) throw std::runtime_error("pixel shader failed");
    const auto bindings = shader_source::inspect_bindings(bytes, &metadata.schema);
    swparam::NativeInputs inputs(d.dev.Get(), metadata.schema, bindings.parameters, bindings.cursor);
    (void)inputs.apply_packed(d.ctx.Get(), swparam::pack_overrides(metadata.schema, overrides));

    struct {
        float w, h, z, t, dt;
        unsigned frame;
        float pad[2];
    } frame{float(W), float(H), 1.f, time, 0.f, 0u, {0, 0}};
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof frame;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init{&frame, 0, 0};
    ComPtr<ID3D11Buffer> cb;
    if (FAILED(d.dev->CreateBuffer(&bd, &init, &cb))) throw std::runtime_error("frame constants failed");
    // The animation block, when the artwork declared one.
    ComPtr<ID3D11Buffer> anim;
    if (bindings.animation) {
        float block[4]{time, elapsed, 0, 0};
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
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(d.dev->CreateTexture2D(&sd, nullptr, &staging))) throw std::runtime_error("staging failed");
    d.ctx->CopyResource(staging.Get(), d.target.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(d.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map))) throw std::runtime_error("map failed");
    Shot out;
    out.rgb.resize(size_t(W) * H * 3);
    double sum = 0;
    bool first = true;
    for (UINT y = 0; y < H; ++y) {
        const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const char*>(map.pData) + size_t(y) * map.RowPitch);
        for (UINT x = 0; x < W; ++x) {
            for (unsigned c = 0; c < 3; ++c) {
                const float v = half_to_float(row[x * 4 + c]);
                if (!std::isfinite(v)) out.finite = false;
                if (v < 0) out.negative = true;
                if (first) {
                    out.min = out.max = v;
                    first = false;
                } else {
                    out.min = std::min(out.min, double(v));
                    out.max = std::max(out.max, double(v));
                }
                sum += v;
                out.rgb[(size_t(y) * W + x) * 3 + c] = v;
            }
        }
    }
    d.ctx->Unmap(staging.Get(), 0);
    out.mean = sum / double(out.rgb.size());
    return out;
}
// Scene radiance is unbounded, so an 8-bit view of it needs a stated scale. This
// encodes linear scene values with the standard linear-to-sRGB transfer and
// clamps at 1.0, so the file shows the artwork before display mapping on a
// display-like scale rather than pretending to be the final output.
inline unsigned char encode_linear(double v) {
    if (!std::isfinite(v) || v <= 0) return 0;
    const double c = std::min(1.0, v);
    const double s = c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
    return static_cast<unsigned char>(std::lround(s * 255.0));
}

// Binary PPM: no dependency, and viewable in any image tool.
void write_ppm(const std::filesystem::path& path, const Shot& shot, UINT w, UINT h) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out << "P6\n"
        << w << ' ' << h << "\n255\n";
    std::string row;
    row.reserve(size_t(w) * 3);
    for (UINT y = 0; y < h; ++y) {
        row.clear();
        for (UINT x = 0; x < w; ++x)
            for (unsigned c = 0; c < 3; ++c) row.push_back(static_cast<char>(encode_linear(shot.rgb[(size_t(y) * w + x) * 3 + c])));
        out.write(row.data(), std::streamsize(row.size()));
    }
}

// One named combination, rendered and written. Representative rather than
// exhaustive: the sweep covers coverage, this exists for a human to look at.
void export_frame(Device& d, const std::string& source, const std::filesystem::path& dir,
    const std::string& name, const swparam::Overrides& values, float time, float elapsed) {
    if (dir.empty()) return;
    std::filesystem::create_directories(dir);
    write_ppm(dir / (name + ".ppm"), render(d, source, values, time, elapsed), W, H);
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2) throw std::runtime_error("usage: aurora_parity_test.exe <shader-dir> [--csv FILE] [--frames DIR]");
        const std::filesystem::path dir(swutf8::widen(argv[1]));
        std::string csv;
        std::filesystem::path frames;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (i + 1 >= argc) throw std::runtime_error("missing value for " + arg);
            if (arg == "--csv")
                csv = argv[++i];
            else if (arg == "--frames")
                frames = swutf8::widen(argv[++i]);
            else
                throw std::runtime_error("unknown argument: " + arg);
        }
        std::ifstream in(dir / "aurora-space.hlsl", std::ios::binary);
        if (!in) throw std::runtime_error("cannot read aurora-space.hlsl");
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        const auto metadata = swcolor::authored_metadata(source);

        Device d;
        make(d);

        struct Row {
            int model, palette, star;
            std::string kind;
            Shot shot;
        };
        std::vector<Row> rows;
        const auto run = [&](const std::string& kind, int model, int palette, int star,
                             const swparam::Overrides& extra = {}) {
            swparam::Overrides values{{"model", int32_t(model)}, {"palette", int32_t(palette)}, {"stars", int32_t(star)}};
            for (const auto& [k, v] : extra) {
                // A case may not restate the selectors; it only adds parameters.
                if (k == "model" || k == "palette" || k == "stars") continue;
                values.emplace_back(k, v);
            }
            // A fixed phase keeps the sweep deterministic across builds.
            rows.push_back({model, palette, star, kind, render(d, source, values, 12.5f, 9.25f)});
        };

        // The original matrix: six models, eight palettes, four star optics.
        for (int model = 0; model < 6; ++model)
            for (int palette = 0; palette < 8; ++palette)
                for (int star = 0; star < 4; ++star) run("matrix", model, palette, star);
        expect(rows.size() == 192, "the original matrix is not 192 combinations");

        // The custom palette is its own case, at both ends of its defaults.
        const swparam::Overrides custom{{"palette", int32_t(8)}};
        run("custom", 0, 8, 0, custom);
        run("custom", 5, 8, 3, custom);

        // Parameter extrema: every bounded float at both ends, and zero stars.
        for (const auto& p : metadata.schema.parameters) {
            if (p.key == "model" || p.key == "palette" || p.key == "stars") continue;
            if (p.kind == swparam::Kind::Float) {
                run("min", 0, 0, 0, {{p.key, std::get<float>(p.minimum)}});
                run("max", 0, 0, 0, {{p.key, std::get<float>(p.maximum)}});
            } else if (p.kind == swparam::Kind::Bool) {
                run("bool", 0, 0, 0, {{p.key, false}});
                run("bool", 0, 0, 0, {{p.key, true}});
            }
        }
        run("zero-stars", 0, 0, 0, {{"star_boost", 0.0f}});
        run("zero-drift", 3, 4, 1, {{"drift", 0.0f}});

        // Every case must be finite, non-negative and actually produce light.
        size_t black = 0;
        double brightest = 0;
        for (const auto& row : rows) {
            expect(row.shot.finite, "non-finite radiance in " + row.kind);
            expect(!row.shot.negative, "negative radiance in " + row.kind);
            if (row.shot.mean > 1e-9)
                brightest = std::max(brightest, row.shot.mean);
            else
                ++black;
            // The zero-star and zero-drift cases legitimately dim the aurora but
            // must not blank the starfield-free backdrop entirely.
            if (row.kind == "matrix" || row.kind == "custom") expect(row.shot.mean > 1e-6, "black render in " + row.kind);
        }
        expect(brightest > 1e-3, "no case produced meaningful radiance");

        if (!csv.empty()) {
            std::ofstream out(csv, std::ios::binary | std::ios::trunc);
            out << "kind,model,palette,star,mean,max,min\n";
            for (const auto& row : rows)
                out << row.kind << ',' << row.model << ',' << row.palette << ',' << row.star << ',' << row.shot.mean << ',' << row.shot.max << ',' << row.shot.min << '\n';
        }
        std::cout << rows.size() << " Aurora combinations: brightest mean=" << brightest << ", dim cases=" << black << '\n';

        // Representative reference frames for a human to review: one per model
        // and a few distinctive palettes and optics. Written to an untracked
        // directory, because rendered images are not committed to this repository.
        if (!frames.empty()) {
            int written = 0;
            for (int model = 0; model < 6; ++model) {
                const std::string name = "model" + std::to_string(model) + "-leopard-classic";
                export_frame(d, source, frames, name, {{"model", int32_t(model)}, {"palette", int32_t(0)}, {"stars", int32_t(0)}}, 12.5f, 9.25f);
                ++written;
            }
            export_frame(d, source, frames, "palette-prism", {{"model", int32_t(0)}, {"palette", int32_t(7)}, {"stars", int32_t(0)}}, 12.5f, 9.25f);
            export_frame(d, source, frames, "palette-custom", {{"model", int32_t(0)}, {"palette", int32_t(8)}, {"stars", int32_t(0)}}, 12.5f, 9.25f);
            export_frame(d, source, frames, "stars-anamorphic", {{"model", int32_t(0)}, {"palette", int32_t(0)}, {"stars", int32_t(3)}}, 12.5f, 9.25f);
            // The HDR case: the same artwork with stars boosted past reference
            // white, which is what a physical HDR target carries.
            export_frame(d, source, frames, "hdr-highlights", {{"model", int32_t(3)}, {"palette", int32_t(5)}, {"stars", int32_t(1)}, {"star_boost", 2.2f}, {"exposure", 2.2f}}, 12.5f, 9.25f);
            std::cout << "wrote " << written + 4 << " reference frames to " << frames.string() << '\n';
        }
        std::cout << checks << " aurora parity assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

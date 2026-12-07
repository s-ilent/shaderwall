// Renders every catalogue entry through the real runtime path and reports what
// it produced. This is the check that a wallpaper is actually usable: the file
// resolves out of the shipped catalogue, loads, compiles and draws a frame.
//
// Off-screen only. The render target is application-owned; nothing touches the
// desktop.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "display_color.h"
#include "render_graph.h"
#include "shader_source.h"

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

// The plain tests avoid tomlplusplus (it does not compile under the plain-test
// configuration), so the catalogue is read with a minimal parser here. It only
// needs the entries, which the shipped file keeps to three keys per table.
namespace {
struct Entry {
    std::string id, file, title;
};

std::vector<Entry> read_catalogue(const fs::path& path) {
    std::vector<Entry> out;
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open catalogue: " + path.string());
    Entry cur;
    bool open = false;
    std::string line;
    auto flush = [&] {
        if (open && !cur.id.empty() && !cur.file.empty()) out.push_back(cur);
        cur = Entry{};
        open = false;
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("[[bundled]]", 0) == 0) {
            flush();
            open = true;
            continue;
        }
        if (!open) continue;
        auto value = [&](const char* key) -> std::string {
            const std::string prefix = std::string(key) + " = ";
            if (line.rfind(prefix, 0) != 0) return {};
            auto v = line.substr(prefix.size());
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            return v;
        };
        if (auto v = value("id"); !v.empty()) cur.id = v;
        if (auto v = value("file"); !v.empty()) cur.file = v;
        if (auto v = value("title"); !v.empty()) cur.title = v;
    }
    flush();
    return out;
}
} // namespace

namespace {
struct Shot {
    double mean = 0, maxv = 0;
    unsigned finite = 0, total = 0;
    bool any = false;
};

// A tiny off-screen target is enough to prove a shader draws; correctness of the
// artwork is a separate visual question.
constexpr UINT W = 160, H = 90;

struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> rtv;
};

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed");
}

float half_to_float(uint16_t h) {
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
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | uint32_t((exp - 15 + 127) << 23) | (mant << 13);
    }
    float out;
    std::memcpy(&out, &bits, sizeof out);
    return out;
}
} // namespace

int main(int argc, char** argv) {
    try {
        const fs::path exe = argc > 1 ? fs::path(argv[1]) : fs::path("build/bin");
        const auto entries = read_catalogue(exe / "defaults.toml");
        std::cout << "catalogue entries: " << entries.size() << '\n';

        Device d;
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                  nullptr, 0, D3D11_SDK_VERSION, &d.dev, nullptr, &d.ctx),
            "device");
        {
            ComPtr<IDXGIDevice> dx;
            ComPtr<IDXGIAdapter> ad;
            d.dev.As(&dx);
            dx->GetAdapter(&ad);
            DXGI_ADAPTER_DESC dd{};
            ad->GetDesc(&dd);
            std::wcout << L"Adapter: " << dd.Description << L'\n';
        }
        const char vsrc[] =
            "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
        ComPtr<ID3DBlob> blob;
        check(D3DCompile(vsrc, sizeof(vsrc) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, nullptr), "vs");
        check(d.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &d.vs), "vs object");
        D3D11_TEXTURE2D_DESC td{};
        td.Width = W;
        td.Height = H;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        check(d.dev->CreateTexture2D(&td, nullptr, &d.target), "target");
        check(d.dev->CreateRenderTargetView(d.target.Get(), nullptr, &d.rtv), "rtv");

        swgraph::ImmutableGpu cache;
        std::vector<std::string> failures;
        unsigned ok = 0;
        size_t cacheHits = 0, cacheMisses = 0;
        for (const auto& e : entries) {
            const auto payload = exe / "shaders" / fs::path(swutf8::widen(e.file));
            std::string status = "ok";
            Shot shot;
            try {
                if (!fs::is_regular_file(payload)) throw std::runtime_error("payload missing: " + payload.string());
                auto prepared = shader_source::prepare(payload, nullptr, true);
                // Mirror the renderer's dispatch: native HLSL goes through the
                // single-pass wrapper, everything else through the graph executor.
                std::unique_ptr<swgraph::Graph> graph;
                std::unique_ptr<swparam::NativeInputs> graphInputs;
                if (prepared.type == shader_source::Kind::Hlsl) {
                    d.ctx->ClearRenderTargetView(d.rtv.Get(), std::array<float, 4>{}.data());
                } else {
                    const swp::Package pkg = prepared.hasGraph ? prepared.graphPackage : swp::parse(prepared.source);
                    graph = std::make_unique<swgraph::Graph>(d.dev.Get(), d.ctx.Get(), W, H, pkg, &cache);
                    // A parameterised graph refuses to draw without its bound
                    // inputs, exactly as the renderer supplies them.
                    auto packed = swparam::pack_overrides(pkg.schema, {});
                    graphInputs = std::make_unique<swparam::NativeInputs>(d.dev.Get(), pkg.schema,
                        graph->usesParameters, graph->usesCursor);
                    graphInputs->apply_packed(d.ctx.Get(), std::move(packed));
                }
                if (graph) {
                    // Two frames: history buffers and mip chains need a second pass.
                    for (unsigned f = 0; f < 2; ++f) {
                        swgraph::Frame fr{float(W), float(H), 1.f, 0.5f + float(f), 0.016f, f, {0, 0}};
                        d.ctx->ClearRenderTargetView(d.rtv.Get(), std::array<float, 4>{}.data());
                        graph->draw(fr, d.vs.Get(), d.rtv.Get(), nullptr, nullptr,
                            swcolor::shader_info(swcolor::preview_display()), graphInputs.get());
                    }
                } else {
                    // Single-pass path: compile the native wrapper and draw once.
                    const auto wrapped = swnative::wrap(prepared.source);
                    ComPtr<ID3DBlob> code, errs;
                    const HRESULT hr = D3DCompile(wrapped.data(), wrapped.size(), nullptr, nullptr, nullptr, "main", "ps_5_0",
                        D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errs);
                    if (FAILED(hr)) {
                        std::string text = errs ? std::string(static_cast<const char*>(errs->GetBufferPointer()), errs->GetBufferSize()) : "";
                        throw std::runtime_error("compile failed: " + text.substr(0, 200));
                    }
                    ComPtr<ID3D11PixelShader> ps;
                    check(d.dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps), "ps");
                    auto meta = swcolor::authored_metadata(prepared.source);
                    swparam::NativeInputs inputs(d.dev.Get(), meta.schema, {}, false);
                    struct {
                        float w, h, z, t, dt;
                        unsigned frame;
                        float pad[2];
                    } frame{float(W), float(H), 1.f, 1.f, 0.016f, 1u, {0, 0}};
                    ComPtr<ID3D11Buffer> cb;
                    D3D11_BUFFER_DESC bd{};
                    bd.ByteWidth = sizeof frame;
                    bd.Usage = D3D11_USAGE_DEFAULT;
                    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                    check(d.dev->CreateBuffer(&bd, nullptr, &cb), "cb");
                    d.ctx->UpdateSubresource(cb.Get(), 0, nullptr, &frame, 0, 0);
                    ID3D11Buffer* cbs[8]{cb.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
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
                }
                d.ctx->Flush();
                // Read back and report simple statistics so a blank or NaN shader
                // is distinguishable from one that actually drew.
                D3D11_TEXTURE2D_DESC sd = td;
                sd.Usage = D3D11_USAGE_STAGING;
                sd.BindFlags = 0;
                sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                ComPtr<ID3D11Texture2D> staging;
                check(d.dev->CreateTexture2D(&sd, nullptr, &staging), "staging");
                d.ctx->CopyResource(staging.Get(), d.target.Get());
                D3D11_MAPPED_SUBRESOURCE m{};
                check(d.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m), "map");
                double sum = 0, mx = 0;
                for (UINT y = 0; y < H; ++y) {
                    const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const char*>(m.pData) + size_t(y) * m.RowPitch);
                    for (UINT x = 0; x < W * 3; ++x) {
                        const float v = half_to_float(row[x]);
                        ++shot.total;
                        if (std::isfinite(v)) {
                            ++shot.finite;
                            sum += v;
                            mx = std::max<double>(mx, v);
                        }
                    }
                }
                d.ctx->Unmap(staging.Get(), 0);
                shot.mean = shot.total ? sum / shot.total : 0;
                shot.maxv = mx;
                shot.any = true;
                if (shot.finite != shot.total)
                    status = "non-finite pixels";
                else if (shot.maxv <= 0.0)
                    status = "rendered black";
            } catch (const std::exception& ex) {
                status = ex.what();
            }
            if (status == "ok") {
                ++ok;
                std::printf("%-22s ok    mean=%.4f max=%.3f\n", e.id.c_str(), shot.mean, shot.maxv);
            } else {
                failures.push_back(e.id + ": " + status);
                std::printf("%-22s FAIL  %s\n", e.id.c_str(), status.c_str());
            }
        }
        std::printf("\n%d/%zu entries rendered\n", ok, entries.size());
        for (const auto& f : failures) std::cout << "  " << f << '\n';
        return failures.empty() ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

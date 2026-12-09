// WARP, off-screen only: validate SDR FP16 bits and HDR mapper values. No desktop access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include "shader_compiler.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstdint>
#include <cmath>
#include <limits>
#include <algorithm>
#include <array>
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
using Microsoft::WRL::ComPtr;
using swgraph::check;
static ComPtr<ID3DBlob> compile(const std::string& src, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = swcompile::compile_raw(src.data(), src.size(), profile, code, errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), static_cast<std::streamsize>(errors->GetBufferSize()));
    check(hr, "compile");
    return code;
}
#ifdef SW_VERIFY_ABI_SUITE
#include "verify_d3d11_session.h"
int swverify_hdr_abi_test(int argc, wchar_t** argv, swverify::D3D11Session& session) {
#else
int wmain(int argc, wchar_t** argv) {
#endif
    try {
        if (argc != 4) throw std::runtime_error("Usage: hdr_abi_test hdr-abi.hlsl hdr-abi.dxbc hdr-graph.swp");
        constexpr UINT W = 4, H = 2;
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
#ifdef SW_VERIFY_ABI_SUITE
        session.acquire(dev, ctx);
#else
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "WARP");
#endif
        auto vsCode = compile(swnative::vertexSource, "vs_5_0");
        ComPtr<ID3D11VertexShader> vs;
        check(dev->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs), "VS");
        D3D11_TEXTURE2D_DESC d{};
        d.Width = W;
        d.Height = H;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> color, staging;
        ComPtr<ID3D11RenderTargetView> rtv;
        check(dev->CreateTexture2D(&d, nullptr, &color), "FP16 render target");
        check(dev->CreateRenderTargetView(color.Get(), nullptr, &rtv), "FP16 RTV");
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&d, nullptr, &staging), "FP16 staging");
        swgraph::Frame frame{float(W), float(H), 1, 0, 0, 0, {0, 0}};
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(frame);
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA initial{};
        initial.pSysMem = &frame;
        ComPtr<ID3D11Buffer> cb, displayCB;
        check(dev->CreateBuffer(&bd, &initial, &cb), "frame CB");
        auto display = swcolor::shader_info(swcolor::describe({swcolor::Mode::HDR, 200, 1000}));
        bd.ByteWidth = sizeof(display);
        initial.pSysMem = &display;
        check(dev->CreateBuffer(&bd, &initial, &displayCB), "display CB");
        auto* displayBinding = displayCB.Get();
        ctx->PSSetConstantBuffers(7, 1, &displayBinding);
        unsigned comparisons = 0;
        auto half = [](uint16_t h) {
            const unsigned e = (h >> 10) & 31, m = h & 1023;
            if (e == 31) return std::numeric_limits<float>::quiet_NaN();
            const float v = e ? std::ldexp(1.f + m / 1024.f, int(e) - 15) : std::ldexp(float(m), -24);
            return h & 0x8000 ? -v : v;
        };
        auto read = [&](int mode) {
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            ctx->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "FP16 readback");
            unsigned errors = 0;
            // Float32 CPU evaluation of the shared GT7 shader (tools/test_gt7.py).
            // LUT interpolation, PQ transcendental operations and FP16 storage permit small differences.
            const float expectedHDR[4][4] = {
                {6.23667f, -.005279f, 2.49392f, 1}, {6.23236f, -.006094f, 1.24609f, 1},
                {19.1914f, 1.05396f, 2.59058f, 1}, {19.2823f, 1.00375f, 1.65553f, 1}};
            for (UINT y = 0; y < H; ++y)
                for (UINT x = 0; x < W; ++x) {
                    const uint16_t expectedSDR[4] = {0x4100, 0, static_cast<uint16_t>(y ? 0x3848 : 0x4100), 0x3c00};
                    const float* expected = expectedHDR[mode == 1 ? (x < 2 ? 0 : 2) + y : 1];
                    const auto* p = static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch + 8 * x;
                    for (unsigned c = 0; c < 4; ++c) {
                        uint16_t actual;
                        std::memcpy(&actual, p + 2 * c, 2);
                        ++comparisons;
                        // The SDR path converts in float and stores to FP16, so the last
                        // bit is compiler-dependent; one ULP covers the rounding of that
                        // conversion while still rejecting a wrong transform.
                        const bool sdrOk = std::abs(int(actual) - int(expectedSDR[c])) <= 1;
                        const bool ok = mode == 0 ? sdrOk
                            : c == 3              ? actual == 0x3c00
                                                  : std::abs(half(actual) - expected[c]) <= .025f + .002f * std::abs(expected[c]);
                        if (!ok) {
                            ++errors;
                            std::cerr << "mode " << mode << " pixel " << x << ',' << y << " channel " << c << " got " << half(actual) << '\n';
                        }
                    }
                }
            ctx->Unmap(staging.Get(), 0);
            if (errors) throw std::runtime_error("FP16 values differ");
        };
        swcolor::DisplayLut lut;
        auto draw = [&](const void* code, size_t size, int mode) {ComPtr<ID3D11PixelShader> ps;check(dev->CreatePixelShader(code,size,nullptr,&ps),"PS");ID3D11Buffer* b=cb.Get();ctx->PSSetConstantBuffers(0,1,&b);D3D11_VIEWPORT vp{0,0,float(W),float(H),0,1};ctx->RSSetViewports(1,&vp);auto* v=rtv.Get();ctx->OMSetRenderTargets(1,&v,nullptr);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);auto bindings=shader_source::inspect_bindings(std::string(static_cast<const char*>(code),size));if(bindings.lut!=(mode!=0))throw std::runtime_error("Expected host LUT binding for HDR only");if(bindings.lut)lut.bind(dev.Get(),ctx.Get(),display,bindings.lutSlot);ctx->Draw(3,0);if(bindings.lut)swcolor::DisplayLut::unbind(ctx.Get());read(mode); };
        auto source = shader_source::read(argv[1]);
        for (int mode = 0; mode <= 1; ++mode) {
            auto code = compile(swnative::wrap(mode == 0 ? source.substr(source.find('\n') + 1) : source), "ps_5_0");
            draw(code->GetBufferPointer(), code->GetBufferSize(), mode);
            if (lut.bake_count() != unsigned(mode)) throw std::runtime_error("LUT must bake only for HDR-authored source");
        }
        auto translated = shader_source::read(argv[2]);
        draw(translated.data(), translated.size(), 1);
        if (lut.bake_count() != 1) throw std::runtime_error("Unchanged display rebaked LUT");
        auto wide = compile(swnative::wrap("// @shaderwall hdr\n// @shaderwall gamut rec2020\nvoid mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}"), "ps_5_0");
        auto wideBindings = shader_source::inspect_bindings(std::string(static_cast<const char*>(wide->GetBufferPointer()), wide->GetBufferSize()));
        if (!wideBindings.lut || wideBindings.lutSlot != 11) throw std::runtime_error("Rec.2020 LUT binding missing");
        lut.bind(dev.Get(), ctx.Get(), display, wideBindings.lutSlot);
        swcolor::DisplayLut::unbind(ctx.Get());
        if (lut.bake_count() != 2) throw std::runtime_error("Changed gamut must rebake LUT");
        lut.bind(dev.Get(), ctx.Get(), display, wideBindings.lutSlot);
        swcolor::DisplayLut::unbind(ctx.Get());
        if (lut.bake_count() != 2) throw std::runtime_error("Unchanged gamut rebaked LUT");
        lut.bind(dev.Get(), ctx.Get(), display, 10);
        swcolor::DisplayLut::unbind(ctx.Get());
        if (lut.bake_count() != 3) throw std::runtime_error("Rec.709 LUT not restored");
        auto package = swp::parse(shader_source::read(argv[3]));
        swp::require_authored_mode(package, true);
        swgraph::Graph graph(dev.Get(), ctx.Get(), W, H, package);
        for (int i = 0; i < 2; ++i) {
            frame.frame = static_cast<uint32_t>(i);
            auto target = swcolor::shader_info(swcolor::describe({swcolor::Mode::HDR, i == 0 ? 200.f : 100.f, 1000}));
            graph.draw(frame, vs.Get(), rtv.Get(), nullptr, nullptr, target);
            read(2 + i);
            if (graph.lut_bakes() != unsigned(i + 1)) throw std::runtime_error("Graph LUT must rebake after white changes");
        }
        {
            swgraph::ImmutableGpu cache;
            swcolor::DisplayLut first, second;
            const auto target = swcolor::shader_info(swcolor::describe({swcolor::Mode::HDR, 200, 1000}));
            auto bind = [&](swcolor::DisplayLut& instance, const swcolor::DisplayInfo& info, unsigned slot) {
                instance.bind(dev.Get(), ctx.Get(), info, slot, &cache.luts);
                ComPtr<ID3D11ShaderResourceView> result;
                ctx->PSGetShaderResources(slot, 1, &result);
                swcolor::DisplayLut::unbind(ctx.Get());
                return result;
            };
            auto a = bind(first, target, 10);
            auto b = bind(second, target, 10);
            if (!a || a.Get() != b.Get() || first.bake_count() != 1 || second.bake_count() != 0)
                throw std::runtime_error("Matching outputs did not share LUT");
            auto c = bind(first, target, 11);
            if (c.Get() == b.Get() || first.bake_count() != 2)
                throw std::runtime_error("Different gamut reused mutable LUT");
            auto changed = target;
            changed.whiteNits = 100;
            auto d = bind(first, changed, 10);
            if (d.Get() == b.Get() || first.bake_count() != 3)
                throw std::runtime_error("Different white reused mutable LUT");
            if (bind(first, target, 10).Get() != b.Get() || first.bake_count() != 3)
                throw std::runtime_error("Live matching LUT was rebaked");
            {
                swgraph::Graph sharedGraph(dev.Get(), ctx.Get(), W, H, package, &cache);
                sharedGraph.draw(frame, vs.Get(), rtv.Get(), nullptr, nullptr, target);
                if (sharedGraph.lut_bakes() != 0) throw std::runtime_error("Native and graph LUTs not shared");
            }
            first.reset();
            second.reset();
            cache.luts.textures.prune();
            if (cache.luts.textures.count() || !cache.luts.baker.expired()) throw std::runtime_error("Unused LUT resources pinned by cache");
        }
        // Exercise native and translated HDR/SDR wrappers on a packed WARP target.
        d.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        d.CPUAccessFlags = 0;
        ComPtr<ID3D11Texture2D> pqColor, pqStaging;
        ComPtr<ID3D11RenderTargetView> pqRTV;
        check(dev->CreateTexture2D(&d, nullptr, &pqColor), "PQ render target");
        check(dev->CreateRenderTargetView(pqColor.Get(), nullptr, &pqRTV), "PQ RTV");
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&d, nullptr, &pqStaging), "PQ staging");
        display.encoding = swcolor::SurfaceEncoding::PQ2020;
        initial.pSysMem = &display;
        ComPtr<ID3D11Buffer> pqCB;
        check(dev->CreateBuffer(&bd, &initial, &pqCB), "PQ display CB");
        auto pqCode = [](double nits) {
            const double a = std::pow(std::clamp(nits / 10000., 0., 1.), 2610. / 16384.);
            return int(std::lround(1023. * std::pow((3424. / 4096. + 2413. / 128. * a) / (1. + 2392. / 128. * a), 2523. / 32.)));
        };
        auto drawPQ = [&](const void* bytes, size_t size, bool hdr, const std::array<int, 3>& expected) {
            ComPtr<ID3D11PixelShader> ps;
            check(dev->CreatePixelShader(bytes, size, nullptr, &ps), "PQ PS");
            auto* frameCB = cb.Get();
            auto* displayConstants = pqCB.Get();
            ctx->PSSetConstantBuffers(0, 1, &frameCB);
            ctx->PSSetConstantBuffers(7, 1, &displayConstants);
            D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
            ctx->RSSetViewports(1, &vp);
            auto* view = pqRTV.Get();
            ctx->OMSetRenderTargets(1, &view, nullptr);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(vs.Get(), nullptr, 0);
            ctx->PSSetShader(ps.Get(), nullptr, 0);
            if (hdr) lut.bind(dev.Get(), ctx.Get(), display, 10);
            ctx->Draw(3, 0);
            if (hdr) swcolor::DisplayLut::unbind(ctx.Get());
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            ctx->CopyResource(pqStaging.Get(), pqColor.Get());
            D3D11_MAPPED_SUBRESOURCE m{};
            check(ctx->Map(pqStaging.Get(), 0, D3D11_MAP_READ, 0, &m), "PQ readback");
            uint32_t pixel;
            std::memcpy(&pixel, m.pData, sizeof pixel);
            ctx->Unmap(pqStaging.Get(), 0);
            for (unsigned ch = 0; ch < 3; ++ch)
                if (std::abs(int((pixel >> (ch * 10)) & 1023u) - expected[ch]) > 2)
                    throw std::runtime_error("Packed PQ value differs");
            if ((pixel >> 30) != 3) throw std::runtime_error("Packed PQ alpha differs");
        };
        auto pqSDR = compile(swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(1,1,1,1);}"), "ps_5_0");
        const int whiteCode = pqCode(200.);
        drawPQ(pqSDR->GetBufferPointer(), pqSDR->GetBufferSize(), false, {whiteCode, whiteCode, whiteCode});
        auto pqHDR = compile(swnative::wrap("// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(2,2,2,1);}"), "ps_5_0");
        const int highlightCode = pqCode(400.);
        drawPQ(pqHDR->GetBufferPointer(), pqHDR->GetBufferSize(), true, {highlightCode, highlightCode, highlightCode});
        // Existing GLSL fixture's top-left pixel, interpreted in Rec.2020 nits.
        drawPQ(translated.data(), translated.size(), true, {pqCode(80. * (.62740390 * 6.23667 - .32928304 * .005279 + .04331306 * 2.49392)), pqCode(80. * (.06909729 * 6.23667 - .91954040 * .005279 + .01136231 * 2.49392)), pqCode(80. * (.01639144 * 6.23667 - .08801331 * .005279 + .89559525 * 2.49392))});
        if (lut.bake_count() != 3) throw std::runtime_error("Transport-only change must not rebake the LUT");
        std::cout << "PASS: packed RGB10A2 PQ readback (native SDR/HDR, translated HDR)\n";
        std::cout << "PASS: " << comparisons << " FP16 channel comparisons: native SDR reference-white conversion, native HDR, translated HDR, HDR graph feedback, alpha, orientation\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "HDR ABI: " << e.what() << '\n';
        return 1;
    }
}

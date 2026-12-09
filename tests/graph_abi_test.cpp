// WARP: no window, no desktop capture, no foreground changes.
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
#include <chrono>
#include <thread>
#include <memory>
#include "shader_source.h"
#include "render_graph.h"
using Microsoft::WRL::ComPtr;
using swgraph::check;
#ifdef SW_VERIFY_ABI_SUITE
#include "verify_d3d11_session.h"
int swverify_graph_abi_test(int argc, wchar_t** argv, swverify::D3D11Session& session) {
#else
int wmain(int argc, wchar_t** argv) {
#endif
    try {
        bool timed = argc == 3 && std::wstring(argv[2]) == L"--aggregate-timing";
        if (argc != 2 && !timed) throw std::runtime_error("Usage: graph_abi_test.exe fixture.swp [--aggregate-timing]");
        auto package = swp::parse(shader_source::read(argv[1]));
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
#ifdef SW_VERIFY_ABI_SUITE
        if (timed) throw std::runtime_error("Hardware timing must use the standalone ABI test");
        session.acquire(dev, ctx);
#else
        check(D3D11CreateDevice(nullptr, timed ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "test device");
#endif
        const char source[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
        ComPtr<ID3DBlob> code, errors;
        check(swcompile::compile_raw(source, sizeof(source) - 1, "vs_5_0", code, errors), "VS compile");
        ComPtr<ID3D11VertexShader> vs;
        check(dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs), "VS");
        constexpr UINT W = 8, H = 4;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = W;
        td.Height = H;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> color, staging;
        check(dev->CreateTexture2D(&td, nullptr, &color), "Color");
        ComPtr<ID3D11RenderTargetView> rtv;
        check(dev->CreateRenderTargetView(color.Get(), nullptr, &rtv), "RTV");
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&td, nullptr, &staging), "Staging");
        swgraph::ImmutableGpu cache;
        swgraph::Graph graph(dev.Get(), ctx.Get(), W, H, package, &cache);
        std::unique_ptr<swgraph::Graph> independent;
        if (!timed) {
            auto shaderHits = cache.shaders.hit_count(), assetHits = cache.textures.hit_count();
            independent = std::make_unique<swgraph::Graph>(dev.Get(), ctx.Get(), W, H, package, &cache);
            if (cache.shaders.hit_count() <= shaderHits || cache.textures.hit_count() <= assetHits) throw std::runtime_error("Immutable graph resources were not reused");
        }
        unsigned failures = 0;
        std::unique_ptr<GpuTiming> timing;
        if (timed) {
            timing = std::make_unique<GpuTiming>(dev.Get());
            if (!timing->valid) throw std::runtime_error("Aggregate timestamp queries unavailable");
        }
        std::vector<unsigned char> firstPixels;
        for (unsigned f = 0; f < 4; ++f) {
            float t = float(f) * .25f;
            auto* slot = timing ? timing->start(ctx.Get(), f, 0) : nullptr;
            graph.draw({float(W), float(H), 1, t, .25f, f, {0, 0}}, vs.Get(), rtv.Get(), timing.get(), slot);
            if (timing) timing->end(ctx.Get(), slot);
            ctx->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Map");
            for (UINT y = 0; y < H; ++y)
                for (UINT x = 0; x < W; ++x) {
                    unsigned ly = H - y - 1;
                    float expected[4]{0, 0, 0, 1};
                    if (x < 2) {
                        expected[0] = float(f + 1) * .125f;
                        expected[1] = .5f + float(f) * .125f + (f ? float(f - 1) * .25f * .125f : 0);
                        expected[2] = (float(ly / 2) + .5f) / 2.f;
                    } else if (x < 4) {
                        expected[0] = float(ly % 2);
                        expected[1] = .5f;
                        expected[2] = 1.f;
                    } else {
                        unsigned face = (x - 4 + 4 * ly) % 6;
                        expected[0] = float(32 * (face + 1)) / 255.f;
                        expected[1] = 16.f / 255.f;
                        expected[2] = 64.f / 255.f;
                    }
                    const auto* p = static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch + 4 * x;
                    for (unsigned i = 0; i < 4; ++i) {
                        int e = static_cast<int>(std::lround(std::clamp(expected[i], 0.f, 1.f) * 255));
                        if (std::abs(int(p[i]) - e) > 1) {
                            ++failures;
                            std::cerr << "Frame " << f << " pixel " << x << ',' << y << " channel " << i << ": " << unsigned(p[i]) << " expected " << e << '\n';
                        }
                    }
                }
            if (!f && independent)
                for (UINT y = 0; y < H; ++y) {
                    const auto* row = static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch;
                    firstPixels.insert(firstPixels.end(), row, row + W * 4);
                }
            ctx->Unmap(staging.Get(), 0);
        }
        if (independent) {
            independent->draw({float(W), float(H), 1, 0, .25f, 0, {0, 0}}, vs.Get(), rtv.Get());
            ctx->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Independent graph readback");
            bool equal = true;
            for (UINT y = 0; y < H; ++y) equal &= std::memcmp(static_cast<const unsigned char*>(map.pData) + size_t(y) * map.RowPitch, firstPixels.data() + size_t(y) * W * 4, W * 4) == 0;
            ctx->Unmap(staging.Get(), 0);
            if (!equal) throw std::runtime_error("Shared immutable resources contaminated independent feedback");
            std::cout << "PASS: immutable graph cache reuse and independent feedback\n";
        }
        if (timing) {
            unsigned samples = 0, passes = 0;
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (timing->pending() && std::chrono::steady_clock::now() < until) {
                timing->poll(ctx.Get(), [&](int, uint64_t, double ms) {if(ms>=0)++samples; }, [&](int, uint64_t, unsigned, double) { ++passes; });
                if (timing->pending()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            if (samples != 4 || passes || timing->pending() || timing->rejected || timing->skipped) throw std::runtime_error("Aggregate-only graph timestamp samples failed");
            std::cout << "PASS: 4 aggregate-only graph timing samples, 0 per-pass events\n";
        }
        if (failures) throw std::runtime_error("Graph pixel mismatches");
        std::cout << "PASS: 4 frames, 128 pixels, 512 channels: feedback, forward dependency, current dependency, float alpha, pass scaling, channel ABI, texture row flip/mipmap/repeat, buffer mipmaps, sRGB decode, six cube faces\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Graph ABI: " << e.what() << '\n';
        return 1;
    }
}

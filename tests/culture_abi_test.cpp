// Offscreen native test of the shipped artwork through the SWP8 graph renderer.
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
#include <iostream>
#include <vector>
#include <algorithm>
#include "shader_source.h"
#include "render_graph.h"
#include "static_reflection.h"
using Microsoft::WRL::ComPtr;
using swgraph::check;
#ifdef SW_VERIFY_ABI_SUITE
#include "verify_d3d11_session.h"
int swverify_culture_abi_test(int argc, wchar_t** argv, swverify::D3D11Session& session) {
#else
int wmain(int argc, wchar_t** argv) {
#endif
    try {
        if (argc != 2) throw std::runtime_error("Expected Culture SWP8 package");
        const auto package = swp::parse(shader_source::read(argv[1]));
        if (package.hdr || !package.assets.empty() || package.passes.size() != 2 || package.schema.parameters.size() != 8 || package.schema.presets.size() != 4 || !package.schema.cursor || swstatic::package_static(package, true)) throw std::runtime_error("Culture package contract mismatch");
        const auto& buffer = package.passes.front();
        if (buffer.id != 0 || buffer.format != swp::Format::RG16F || buffer.scale != 250 || !swp::plan(package)[0].history) throw std::runtime_error("Culture feedback resource mismatch");
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
#ifdef SW_VERIFY_ABI_SUITE
        session.acquire(dev, ctx);
#else
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "test device");
#endif
        const char source[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
        ComPtr<ID3DBlob> code, errors;
        check(swcompile::compile_raw(source, sizeof(source) - 1, "vs_5_0", code, errors), "VS compile");
        ComPtr<ID3D11VertexShader> vs;
        check(dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs), "VS");
        constexpr UINT W = 320, H = 180;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = W;
        td.Height = H;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> color, staging;
        check(dev->CreateTexture2D(&td, nullptr, &color), "Culture Image");
        ComPtr<ID3D11RenderTargetView> rtv;
        check(dev->CreateRenderTargetView(color.Get(), nullptr, &rtv), "Culture RTV");
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&td, nullptr, &staging), "Culture staging");
        swgraph::ImmutableGpu cache;
        swgraph::Graph a(dev.Get(), ctx.Get(), W, H, package, &cache), b(dev.Get(), ctx.Get(), W, H, package, &cache);
        if (!a.usesParameters || !a.usesCursor || !b.usesParameters || !b.usesCursor) throw std::runtime_error("Culture inputs missing");
        swparam::NativeInputs ia(dev.Get(), package.schema, a.usesParameters, a.usesCursor), ib(dev.Get(), package.schema, b.usesParameters, b.usesCursor);
        auto draw = [&](swgraph::Graph& graph, swparam::NativeInputs& inputs, unsigned frame, bool readback) {
            graph.draw({float(W), float(H), 1, float(frame) / 30, 1.f / 30, frame, {0, 0}}, vs.Get(), rtv.Get(), nullptr, nullptr, swcolor::shader_info(swcolor::preview_display()), &inputs);
            std::vector<unsigned char> pixels;
            if (!readback) return pixels;
            ctx->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Culture readback");
            pixels.resize(W * H * 4);
            for (UINT y = 0; y < H; ++y) std::copy_n(static_cast<const unsigned char*>(map.pData) + y * map.RowPitch, W * 4, pixels.begin() + y * W * 4);
            ctx->Unmap(staging.Get(), 0);
            for (size_t i = 3; i < pixels.size(); i += 4)
                if (pixels[i] != 255) throw std::runtime_error("Culture Image alpha mismatch");
            return pixels;
        };
        const auto seed = draw(a, ia, 0, true);
        if (seed != draw(b, ib, 0, true)) throw std::runtime_error("Culture initial state nondeterministic");
        for (unsigned f = 1; f < 74; ++f) {
            draw(a, ia, f, false);
            draw(b, ib, f, false);
        }
        auto baseline = draw(b, ib, 74, true);
        if (baseline == seed || baseline != draw(a, ia, 74, true)) throw std::runtime_error("Culture feedback not evolving or not independent");
        const auto* cb = ia.parameters.Get();
        if (!ia.set_parameters(ctx.Get(), {{"palette", int32_t(1)}}) || ia.parameters.Get() != cb) throw std::runtime_error("Culture palette update failed");
        if (draw(a, ia, 75, true) == draw(b, ib, 75, true)) throw std::runtime_error("Culture palette had no effect");
        ia.set_parameters(ctx.Get(), {});
        if (draw(a, ia, 76, true) != draw(b, ib, 76, true)) throw std::runtime_error("Culture recolour changed simulation history");
        a.set_cursor({float(W) / 2, float(H) / 2, 1, 0});
        if (draw(a, ia, 77, true) != draw(b, ib, 77, true)) throw std::runtime_error("Culture hover injected chemistry");
        a.set_cursor({float(W) / 2, float(H) / 2, 1, 1});
        const auto brushed = draw(a, ia, 78, true), neutral = draw(b, ib, 78, true);
        size_t changed = 0;
        for (size_t i = 0; i < brushed.size(); i += 4)
            if (!std::equal(brushed.begin() + i, brushed.begin() + i + 3, neutral.begin() + i)) ++changed;
        if (!changed || changed > W * H / 8) throw std::runtime_error("Culture brush failed or affected nonlocal image");
        std::cout << "Culture WARP: deterministic feedback, live recolour, unchanged history, local brush passed; " << changed << " changed Image pixels\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

// Offscreen WARP regression through the real GLSL -> SWP8 pipeline.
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
#include <array>
#include "shader_source.h"
#include "render_graph.h"
#include "static_reflection.h"
#include "parameter_file.h"
using Microsoft::WRL::ComPtr;
using swgraph::check;
#ifdef SW_VERIFY_ABI_SUITE
#include "verify_d3d11_session.h"
int swverify_graph_inputs_abi_test(int argc, wchar_t** argv, swverify::D3D11Session& session) {
#else
int wmain(int argc, wchar_t** argv) {
#endif
    try {
        if (argc != 2) throw std::runtime_error("Expected graph-inputs.swp");
        auto package = swp::parse(shader_source::read(argv[1]));
        if (package.schema.parameters.size() != 5 || !package.schema.cursor || package.schema.presets.size() != 1 || swparam::file_schema(argv[1]).presets.size() != 1 || swstatic::package_static(package, true)) throw std::runtime_error("Metadata or history classification mismatch");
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
        constexpr UINT W = 8, H = 4;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = W;
        td.Height = H;
        td.MipLevels = td.ArraySize = 1;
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
        swgraph::Graph a(dev.Get(), ctx.Get(), W, H, package, &cache), b(dev.Get(), ctx.Get(), W, H, package, &cache);
        if (!a.usesParameters || !a.usesCursor || !b.usesParameters || !b.usesCursor) throw std::runtime_error("Missing reflected inputs");
        swparam::NativeInputs ia(dev.Get(), package.schema, a.usesParameters, a.usesCursor), ib(dev.Get(), package.schema, b.usesParameters, b.usesCursor);
        if (ia.parameters.Get() == ib.parameters.Get() || ia.cursorBuffer.Get() == ib.cursorBuffer.Get()) throw std::runtime_error("Shared mutable input buffer");
        auto* paramBuffer = ia.parameters.Get();
        auto render = [&](swgraph::Graph& graph, swparam::NativeInputs& inputs, unsigned frame, std::array<int, 3> left, std::array<int, 3> right) {
            graph.draw({float(W), float(H), 1, float(frame), 1, frame, {0, 0}}, vs.Get(), rtv.Get(), nullptr, nullptr, swcolor::shader_info(swcolor::preview_display()), &inputs);
            ctx->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Readback");
            bool ok = true;
            for (UINT y = 0; y < H; ++y)
                for (UINT x = 0; x < W; ++x) {
                    auto* pixel = static_cast<const unsigned char*>(map.pData) + y * map.RowPitch + x * 4;
                    const auto& expected = x < 4 ? left : right;
                    for (size_t c = 0; c < 3; ++c) ok &= std::abs(int(pixel[c]) - expected[c]) <= 1;
                    ok &= pixel[3] == 255;
                }
            ctx->Unmap(staging.Get(), 0);
            if (!ok) throw std::runtime_error("Graph inputs/history pixel mismatch");
            ComPtr<ID3D11Buffer> cb;
            ctx->PSGetConstantBuffers(swparam::parameterSlot, 1, &cb);
            if (cb) throw std::runtime_error("Graph retained parameter buffer binding");
            ctx->PSGetConstantBuffers(swparam::cursorSlot, 1, &cb);
            if (cb) throw std::runtime_error("Graph retained cursor buffer binding");
        };
        a.set_cursor({6, 1, 1, 1});
        render(a, ia, 0, {32, 191, 64}, {64, 55, 255});
        if (!ia.set_parameters(ctx.Get(), package.schema.presets.front().values) || ia.parameters.Get() != paramBuffer) throw std::runtime_error("Preset failed or replaced buffer");
        render(a, ia, 1, {96, 191, 64}, {96, 0, 255}); // prior .125 + new gain .25, not reset
        render(b, ib, 0, {32, 0, 0}, {64, 55, 0});     // independent history and defaults
        bool rejected = false;
        try {
            ia.set_parameters(ctx.Get(), {{"gain", 2.f}});
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        if (!rejected) throw std::runtime_error("Invalid override accepted");
        a.set_cursor({});
        render(a, ia, 2, {159, 0, 0}, {96, 0, 0}); // prior .375 + .25
        rejected = false;
        try {
            (void)swgraph::inspect(package.passes.back());
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        if (!rejected) throw std::runtime_error("Metadata-free graph accepted input bindings");
        rejected = false;
        auto bad = package.schema;
        bad.parameters.clear();
        try {
            (void)swgraph::inspect(package.passes.back(), bad);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        if (!rejected) throw std::runtime_error("Mismatched metadata accepted");
        std::cout << "SWP8 graph feedback, fixed-size cursor, typed inputs, independent state and rejection passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

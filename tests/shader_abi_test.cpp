// Off-screen WARP test. Does not create a window or read the desktop.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include "shader_compiler.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstdint>
#include <cmath>
#include "shader_source.h"
#include "display_color.h"
using Microsoft::WRL::ComPtr;
static void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        std::cerr << what << " HRESULT " << std::hex << static_cast<unsigned long>(hr) << '\n';
        throw std::runtime_error(what);
    }
}
#ifdef SW_VERIFY_ABI_SUITE
#include "verify_d3d11_session.h"
int swverify_shader_abi_test(int argc, wchar_t** argv, swverify::D3D11Session& session) {
#else
int wmain(int argc, wchar_t** argv) {
#endif
    try {
        if (argc != 2) throw std::runtime_error("Usage: shader_abi_test.exe abi-test.dxbc");
        auto code = shader_source::read(argv[1]);
        const auto bindings = shader_source::inspect_bindings(code);
        if (!bindings.date || !bindings.display) throw std::runtime_error("Expected date binding b1 and display binding b7");
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
#ifdef SW_VERIFY_ABI_SUITE
        session.acquire(dev, ctx);
#else
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "WARP device");
#endif
        const char vsSource[] = "float4 main(uint id:SV_VertexID):SV_Position{float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}";
        ComPtr<ID3DBlob> blob, errors;
        check(swcompile::compile_raw(vsSource, sizeof(vsSource) - 1, "vs_5_0", blob, errors), "vertex compile");
        ComPtr<ID3D11VertexShader> vs;
        ComPtr<ID3D11PixelShader> ps;
        check(dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vs), "vertex shader");
        check(dev->CreatePixelShader(code.data(), code.size(), nullptr, &ps), "pixel shader");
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
        check(dev->CreateTexture2D(&td, nullptr, &color), "color target");
        ComPtr<ID3D11RenderTargetView> rtv;
        check(dev->CreateRenderTargetView(color.Get(), nullptr, &rtv), "RTV");
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&td, nullptr, &staging), "staging target");
        struct Frame {
            float w, h, z, t, dt;
            uint32_t frame;
            float padding[2];
        };
        static_assert(sizeof(Frame) == 32);
        Frame frame{float(W), float(H), 1, 2, .05f, 7, {0, 0}};
        float date[]{2026, 11, 4, 3600};
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(Frame);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = &frame;
        ComPtr<ID3D11Buffer> b0, b1, b7;
        check(dev->CreateBuffer(&bd, &data, &b0), "frame CB");
        bd.ByteWidth = sizeof(date);
        data.pSysMem = date;
        check(dev->CreateBuffer(&bd, &data, &b1), "date CB");
        auto display = swcolor::shader_info(swcolor::describe({swcolor::Mode::HDR, 200, 1000}));
        bd.ByteWidth = sizeof(display);
        data.pSysMem = &display;
        check(dev->CreateBuffer(&bd, &data, &b7), "display CB");
        ID3D11Buffer* displayBinding = b7.Get();
        ctx->PSSetConstantBuffers(7, 1, &displayBinding);
        ID3D11Buffer* buffers[]{b0.Get(), b1.Get()};
        ctx->PSSetConstantBuffers(0, 2, buffers);
        ID3D11RenderTargetView* view = rtv.Get();
        ctx->OMSetRenderTargets(1, &view, nullptr);
        D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(), nullptr, 0);
        ctx->PSSetShader(ps.Get(), nullptr, 0);
        float clear[4]{0, 0, 0, 0};
        ctx->ClearRenderTargetView(view, clear);
        ctx->Draw(3, 0);
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        ctx->CopyResource(staging.Get(), color.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "readback");
        // The wrapper converts the authored sRGB value to linear and scales by
        // whiteNits/80 for an HDR display, so the reference applies the same map.
        const double gain = static_cast<double>(display.whiteNits) / double(swcolor::scrgbWhiteNits);
        auto encode = [&](double authored) {
            const double linear = authored <= 0.04045 ? authored / 12.92 : std::pow((authored + 0.055) / 1.055, 2.4);
            return int(std::lround(std::min(1.0, linear * gain) * 255));
        };
        unsigned errorsCount = 0;
        for (UINT y = 0; y < H; ++y)
            for (UINT x = 0; x < W; ++x) {
                auto* p = static_cast<const uint8_t*>(map.pData) + size_t(y) * map.RowPitch + 4 * x;
                int expected[]{encode((x + .5) / W), encode((H - y - .5) / H), encode(0.5), 255};
                for (int c = 0; c < 4; ++c)
                    if (std::abs(int(p[c]) - expected[c]) > 1) {
                        ++errorsCount;
                        std::cerr << "Mismatch pixel " << x << ',' << y << " channel " << c << ": " << unsigned(p[c]) << " vs " << expected[c] << '\n';
                    }
            }
        ctx->Unmap(staging.Get(), 0);
        if (errorsCount) throw std::runtime_error("ABI readback mismatch");
        std::cout << "PASS: 32 off-screen pixels, 128 channels, +/-1 UNORM tolerance; coordinate orientation and uniform ABI\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ABI test: " << e.what() << '\n';
        return 1;
    }
}

#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <stdexcept>
#include "display_color.h"
#include "native_shader.h"
namespace swcolor {
// A lazy, per-output cache. Reuse the same allocation on display metadata
// changes; never bake for SDR-authored shaders or intermediate data passes.
class DisplayLut {
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> baker;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
    DisplayInfo last{};
    bool valid = false;
    unsigned bakes = 0;
    static void require(HRESULT hr, const char* what) {
        if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
    }
    void initialize(ID3D11Device* dev) {
        const std::string source = std::string(swnative::header) + swnative::colorLibrary + "\n#define SW_LUT_SIZE " + std::to_string(lutSize) + "\n" + pqLibrary + gt7Common + gt7Library + R"(
RWTexture3D<float4> swLutOut : register(u0);
[numthreads(4,4,4)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id >= SW_LUT_SIZE)) return;
    float white=swLutWhite(), peak=swLutPeak();
    float3 q=float3(id)/(SW_LUT_SIZE-1);
    float3 c=float3(swLutUnshape(q.r,white),swLutUnshape(q.g,white),swLutUnshape(q.b,white));
    swLutOut[id]=float4(swGT7PreMapDomain(c,white,peak,iDisplay._lutDomain != 0u)/peak,1.0);
}
)";
        Blob code, errors;
        HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (FAILED(hr) && errors) throw std::runtime_error("Colour LUT baker: " + std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()));
        require(hr, "Colour LUT compilation");
        require(dev->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &baker), "Colour LUT compute shader");
        D3D11_TEXTURE3D_DESC tex{};
        tex.Width = tex.Height = tex.Depth = lutSize;
        tex.MipLevels = 1;
        tex.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        tex.Usage = D3D11_USAGE_DEFAULT;
        tex.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Microsoft::WRL::ComPtr<ID3D11Texture3D> texture;
        require(dev->CreateTexture3D(&tex, nullptr, &texture), "Colour LUT texture");
        require(dev->CreateUnorderedAccessView(texture.Get(), nullptr, &uav), "Colour LUT UAV");
        require(dev->CreateShaderResourceView(texture.Get(), nullptr, &srv), "Colour LUT SRV");
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(DisplayInfo);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        require(dev->CreateBuffer(&bd, nullptr, &constants), "Colour LUT constants");
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MaxAnisotropy = 1;
        require(dev->CreateSamplerState(&sd, &sampler), "Colour LUT sampler");
    }

  public:
    unsigned bake_count() const { return bakes; }
    void reset() { *this = DisplayLut{}; }
    static void unbind(ID3D11DeviceContext* ctx) {
        ID3D11ShaderResourceView* v[2]{};
        ID3D11SamplerState* s[2]{};
        ctx->PSSetShaderResources(8, 2, v);
        ctx->PSSetSamplers(8, 2, s);
    }
    void bind(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DisplayInfo& display, unsigned slot = 8) {
        if (!sampler) initialize(dev);
        if (slot != 8 && slot != 9) throw std::runtime_error("Invalid colour LUT slot");
        auto key = lut_target(display);
        key.padding[0] = slot == 9 ? 1u : 0u; // private compute-baker flag
        if (!valid || !same_lut_target(last, key) || last.padding[0] != key.padding[0]) {
            unbind(ctx);
            ctx->UpdateSubresource(constants.Get(), 0, nullptr, &key, 0, 0);
            auto* cb = constants.Get();
            auto* output = uav.Get();
            ctx->CSSetConstantBuffers(7, 1, &cb);
            ctx->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
            ctx->CSSetShader(baker.Get(), nullptr, 0);
            constexpr UINT groups = (lutSize + 3) / 4;
            ctx->Dispatch(groups, groups, groups);
            output = nullptr;
            cb = nullptr;
            ctx->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
            ctx->CSSetConstantBuffers(7, 1, &cb);
            ctx->CSSetShader(nullptr, nullptr, 0);
            last = key;
            valid = true;
            ++bakes;
        }
        auto* v = srv.Get();
        auto* s = sampler.Get();
        ctx->PSSetShaderResources(slot, 1, &v);
        ctx->PSSetSamplers(slot, 1, &s);
    }
};
}

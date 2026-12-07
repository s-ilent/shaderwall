#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include "shader_compiler.h"
#include <wrl/client.h>
#include <stdexcept>
#include "immutable_cache.h"
#include "lut_cache_key.h"
#include "display_color.h"
#include "native_shader.h"
namespace swcolor {
// Device-local resources. The immediate context is used serially by the host.
struct LutTexture {
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
};
class LutBaker {
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> baker;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
    static void require(HRESULT hr, const char* what) {
        if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
    }

  public:
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
    explicit LutBaker(ID3D11Device* dev) {
        const std::string source = std::string(swnative::header) + swnative::colorLibrary + "\n#define SW_LUT_SIZE " + std::to_string(lutSize) + "\n" + pqLibrary + gt7Common + gt7Library + R"(
RWTexture3D<float4> swLutOut : register(u0);
[numthreads(4,4,4)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id >= SW_LUT_SIZE)) return;
    float white=swLutWhite(), peak=swLutPeak();
    float3 q=float3(id)/(SW_LUT_SIZE-1);
    float3 c;
    if ((iDisplay._lutDomain & 2u) != 0u)
        c=float3(swLutUnshapeQuartic(q.r,white),swLutUnshapeQuartic(q.g,white),swLutUnshapeQuartic(q.b,white));
    else
        c=float3(swLutUnshape(q.r,white),swLutUnshape(q.g,white),swLutUnshape(q.b,white));
    swLutOut[id]=float4(swGT7PreMapDomain(c,white,peak,(iDisplay._lutDomain & 1u) != 0u)/peak,1.0);
}
)";
        Blob code, errors;
        HRESULT hr = swcompile::compile_raw(source.data(), source.size(), "cs_5_0", code, errors);
        if (FAILED(hr) && errors) throw std::runtime_error("Colour LUT baker: " + std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()));
        require(hr, "Colour LUT compilation");
        require(dev->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &baker), "Colour LUT compute shader");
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
    static LutTexture allocate(ID3D11Device* dev) {
        LutTexture result;
        D3D11_TEXTURE3D_DESC tex{};
        tex.Width = tex.Height = tex.Depth = lutSize;
        tex.MipLevels = 1;
        tex.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        tex.Usage = D3D11_USAGE_DEFAULT;
        tex.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Microsoft::WRL::ComPtr<ID3D11Texture3D> texture;
        require(dev->CreateTexture3D(&tex, nullptr, &texture), "Colour LUT texture");
        require(dev->CreateUnorderedAccessView(texture.Get(), nullptr, &result.uav), "Colour LUT UAV");
        require(dev->CreateShaderResourceView(texture.Get(), nullptr, &result.srv), "Colour LUT SRV");
        return result;
    }
    void bake(ID3D11DeviceContext* ctx, const DisplayInfo& key, const LutTexture& texture) {
        ctx->UpdateSubresource(constants.Get(), 0, nullptr, &key, 0, 0);
        auto* cb = constants.Get();
        auto* output = texture.uav.Get();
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
    }
};
// Cache entries are immutable once published. Device and immediate-context
// ownership is the same as the other per-adapter immutable GPU resources.
struct SharedLuts {
    swimmutable::Cache<LutTexture> textures{4096, 256};
    std::weak_ptr<LutBaker> baker;
    std::shared_ptr<LutBaker> acquire_baker(ID3D11Device* dev) {
        if (auto existing = baker.lock()) return existing;
        auto created = std::make_shared<LutBaker>(dev);
        baker = created;
        return created;
    }
};
class DisplayLut {
    std::shared_ptr<LutBaker> baker;
    std::shared_ptr<LutTexture> texture;
    SharedLuts* cache = nullptr;
    DisplayInfo last{};
    bool valid = false;
    unsigned bakes = 0;

  public:
    DisplayLut() = default;
    DisplayLut(const DisplayLut&) = delete;
    DisplayLut& operator=(const DisplayLut&) = delete;
    unsigned bake_count() const { return bakes; }
    void reset() {
        texture.reset();
        baker.reset();
        cache = nullptr;
        valid = false;
        bakes = 0;
    }
    static void unbind(ID3D11DeviceContext* ctx) {
        ID3D11ShaderResourceView* v[4]{};
        ID3D11SamplerState* s[4]{};
        ctx->PSSetShaderResources(8, 4, v);
        ctx->PSSetSamplers(8, 4, s);
    }
    void bind(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DisplayInfo& display, unsigned slot = 8, SharedLuts* shared = nullptr) {
        if (slot < 8 || slot > 11) throw std::runtime_error("Invalid colour LUT slot");
        if (shared != cache) {
            reset();
            cache = shared;
        }
        const auto key = lut_bake_target(display, slot);
        if (!valid || !same_lut_bake_target(last, key)) {
            if (!baker) baker = shared ? shared->acquire_baker(dev) : std::make_shared<LutBaker>(dev);
            unbind(ctx);
            if (shared) {
                texture = shared->textures.get(lut_cache_key(key), [&] {
                    auto result = LutBaker::allocate(dev);
                    baker->bake(ctx, key, result);
                    ++bakes;
                    return result;
                });
            } else {
                // A private LUT can still be rebaked in place.
                if (!texture) texture = std::make_shared<LutTexture>(LutBaker::allocate(dev));
                baker->bake(ctx, key, *texture);
                ++bakes;
            }
            last = key;
            valid = true;
        }
        auto* v = texture->srv.Get();
        auto* s = baker->sampler.Get();
        ctx->PSSetShaderResources(slot, 1, &v);
        ctx->PSSetSamplers(slot, 1, &s);
    }
};
}

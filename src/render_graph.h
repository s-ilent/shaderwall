#pragma once
#include <wincodec.h>
#include <objbase.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include "package.h"
#include "display_color.h"
#include "color_lut_win.h"
#include "gpu_timing.h"
#include "immutable_cache.h"
#include "native_inputs.h"
#include "graph_input_reflection.h"
#include "exposure_reflection.h"
#include "shader_compiler.h"
namespace swgraph {
using Microsoft::WRL::ComPtr;
inline void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
struct alignas(16) Frame {
    float w, h, z, t, dt;
    uint32_t frame;
    float pad[2];
};
static_assert(sizeof(Frame) == 32 && offsetof(Frame, frame) == 20);
struct alignas(16) Channels {
    float time[4]{};
    float resolution[4][4]{};
};
static_assert(sizeof(Channels) == 80);
struct Binding {
    bool date = false, channels = false, display = false, lut = false;
    unsigned lutSlot = 0;
    bool parameters = false, cursor = false, exposure = false;
};
inline Binding inspect(const swp::Pass& p, const swparam::Schema& schema = {}) {
    ComPtr<ID3D11ShaderReflection> ref;
    check(swcompile::reflect(p.code.data(), p.code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(ref.GetAddressOf())), "Graph reflection");
    D3D11_SHADER_DESC desc{};
    check(ref->GetDesc(&desc), "Graph reflection description");
    Binding b;
    unsigned lutTexture = 0, lutSampler = 0;
    if (D3D11_SHVER_GET_TYPE(desc.Version) != D3D11_SHVER_PIXEL_SHADER) throw std::runtime_error("SWP requires pixel shaders");
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC d{};
        check(ref->GetResourceBindingDesc(i, &d), "Graph reflection binding");
        if (d.BindCount != 1) throw std::runtime_error("Graph resource arrays unsupported");
        if (d.Type == D3D_SIT_CBUFFER) {
            if (!d.Name) throw std::runtime_error("Graph constant buffer name missing");
            auto* reflected = ref->GetConstantBufferByName(d.Name);
            D3D11_SHADER_BUFFER_DESC cb{};
            if (!reflected) throw std::runtime_error("Graph constant buffer missing");
            check(reflected->GetDesc(&cb), "Graph CB reflection");
            if (d.BindPoint == swparam::parameterSlot || d.BindPoint == swparam::cursorSlot) {
                swparam::inspect_packed(reflected, cb, d.BindPoint, schema);
                b.parameters |= d.BindPoint == swparam::parameterSlot;
                b.cursor |= d.BindPoint == swparam::cursorSlot;
                continue;
            }
            if (d.BindPoint > 2 && d.BindPoint != 7) throw std::runtime_error("Graph constant buffer register invalid");
            const UINT sizes[] = {32, 16, 80};
            if (cb.Size > (d.BindPoint == 7 ? sizeof(swcolor::DisplayInfo) : sizes[d.BindPoint])) throw std::runtime_error("Graph constant buffer ABI mismatch");
            b.date |= d.BindPoint == 1;
            b.channels |= d.BindPoint == 2;
            b.display |= d.BindPoint == 7;
            if (d.BindPoint == 7 && p.id == 4) b.exposure = swexposure::reflected(reflected, cb);
        } else if (d.Type == D3D_SIT_TEXTURE || d.Type == D3D_SIT_SAMPLER) {
            if (p.id == 4 && (d.BindPoint >= 8 && d.BindPoint <= 11)) {
                if (d.Type == D3D_SIT_SAMPLER && !lutSampler) {
                    lutSampler = d.BindPoint;
                    continue;
                }
                if (d.Type == D3D_SIT_TEXTURE && d.Dimension == D3D_SRV_DIMENSION_TEXTURE3D && !lutTexture) {
                    lutTexture = d.BindPoint;
                    continue;
                }
            }
            if (d.BindPoint < 3 || d.BindPoint > 6 || !p.channels[d.BindPoint - 3].kind) throw std::runtime_error("Graph channel register mismatch");
            if (d.Type == D3D_SIT_TEXTURE) {
                auto expected = p.channels[d.BindPoint - 3].kind == 3 ? D3D_SRV_DIMENSION_TEXTURECUBE : D3D_SRV_DIMENSION_TEXTURE2D;
                if (d.Dimension != expected) throw std::runtime_error("Graph texture dimension mismatch");
            }
        } else
            throw std::runtime_error("Unsupported graph shader binding");
    }
    if (lutTexture != lutSampler || (lutTexture && !b.display)) throw std::runtime_error("Incomplete graph colour LUT binding");
    b.lut = lutTexture != 0;
    b.lutSlot = lutTexture;
    return b;
}
struct ComScope {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComScope() {
        if (FAILED(result) && result != RPC_E_CHANGED_MODE) check(result, "COM initialization");
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    ~ComScope() {
        if (SUCCEEDED(result)) CoUninitialize();
    }
};
struct Pixels {
    UINT w = 0, h = 0;
    std::vector<unsigned char> rgba;
};
inline Pixels decode(IWICImagingFactory* factory, const std::string& bytes, bool flip) {
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(&stream), "WIC stream");
    check(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())), static_cast<DWORD>(bytes.size())), "WIC memory stream");
    ComPtr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder), "WIC decoder");
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, &frame), "WIC frame");
    Pixels p;
    check(frame->GetSize(&p.w, &p.h), "WIC size");
    if (!p.w || !p.h || p.w > 4096 || p.h > 4096) throw std::runtime_error("Texture dimensions must be 1..4096");
    ComPtr<IWICFormatConverter> convert;
    check(factory->CreateFormatConverter(&convert), "WIC converter");
    check(convert->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom), "WIC RGBA conversion");
    p.rgba.resize(size_t(p.w) * p.h * 4);
    check(convert->CopyPixels(nullptr, p.w * 4, static_cast<UINT>(p.rgba.size()), p.rgba.data()), "WIC pixels");
    if (flip)
        for (UINT y = 0; y < p.h / 2; ++y) {
            auto a = p.rgba.begin() + size_t(y) * p.w * 4;
            auto b = p.rgba.begin() + size_t(p.h - 1 - y) * p.w * 4;
            std::swap_ranges(a, a + size_t(p.w) * 4, b);
        }
    return p;
}
inline DXGI_FORMAT dxgi_format(swp::Format f) {
    switch (f) {
    case swp::Format::RGBA32F: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case swp::Format::R8: return DXGI_FORMAT_R8_UNORM;
    case swp::Format::R16F: return DXGI_FORMAT_R16_FLOAT;
    case swp::Format::RG8: return DXGI_FORMAT_R8G8_UNORM;
    case swp::Format::R32F: return DXGI_FORMAT_R32_FLOAT;
    case swp::Format::RG16F: return DXGI_FORMAT_R16G16_FLOAT;
    case swp::Format::RGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case swp::Format::RGB10A2: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case swp::Format::R11G11B10F: return DXGI_FORMAT_R11G11B10_FLOAT;
    case swp::Format::RG32F: return DXGI_FORMAT_R32G32_FLOAT;
    case swp::Format::RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    }
    throw std::runtime_error("Unknown buffer format");
}
struct Surface {
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    float time = 0;
};
struct Buffer {
    std::array<Surface, 2> surface;
    UINT w = 0, h = 0;
    bool history = false, mips = false;
};
struct Asset {
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT w = 0, h = 0;
};
struct ImmutableGpu {
    swimmutable::Cache<ComPtr<ID3D11PixelShader>> shaders;
    swimmutable::Cache<Asset> textures;
    swcolor::SharedLuts luts;
    void prune() noexcept {
        shaders.prune();
        textures.prune();
        luts.textures.prune();
    }
    // Declare before temporary leases so failed and successful replacements
    // both discard expired keys after those leases have been released.
    struct PruneOnExit {
        ImmutableGpu* cache;
        ~PruneOnExit() {
            if (cache) cache->prune();
        }
    };
    std::shared_ptr<ComPtr<ID3D11PixelShader>> pixel(ID3D11Device* d, const void* code, size_t size) {
        return shaders.get(std::string(static_cast<const char*>(code), size), [&] {ComPtr<ID3D11PixelShader> ps;check(d->CreatePixelShader(code,size,nullptr,&ps),"Shared pixel shader");return ps; });
    }
};
inline bool cacheable_asset(const swp::Asset& a) {
    size_t n = 64;
    for (const auto& f : a.faces) {
        if (f.size() > 32u * 1024 * 1024 - n) return false;
        n += f.size();
    }
    return n <= 32u * 1024 * 1024;
}
inline std::string asset_key(const swp::Asset& a, bool mips) {
    std::string k;
    auto field = [&](uint64_t v) {for(unsigned i=0;i<8;++i)k.push_back(static_cast<char>((v>>(i*8))&255)); };
    field(a.kind);
    field(a.flags);
    field(mips);
    field(a.faces.size());
    for (const auto& f : a.faces) {
        field(f.size());
        k += f;
    }
    return k;
}
struct Pass {
    uint32_t id = 0;
    std::array<swp::Channel, 4> channel{};
    ComPtr<ID3D11PixelShader> ps;
    std::array<ComPtr<ID3D11SamplerState>, 4> sampler;
    Binding binding;
    std::shared_ptr<ComPtr<ID3D11PixelShader>> shaderLease;
};
class Graph {
    ID3D11Device* dev;
    ID3D11DeviceContext* ctx;
    UINT w, h;
    std::array<Buffer, 4> buffers{};
    std::vector<std::shared_ptr<Asset>> assets;
    std::vector<Pass> passes;
    ComPtr<ID3D11Buffer> frameCB, dateCB, channelCB, displayCB;
    swcolor::DisplayInfo lastDisplay{};
    swcolor::SharedLuts* sharedLuts = nullptr; // The device cache outlives its graphs.
    swcolor::DisplayLut colorLut;
    uint32_t frame = 0;
    swparam::Cursor imageCursor{};
    float origin = 0;
    uint64_t allocated = 0;
    void budget(UINT x, UINT y, UINT bytes, UINT slices, bool mips) {
        uint64_t n = 0;
        for (;;) {
            n += uint64_t(x) * y * bytes * slices;
            if (!mips || (x == 1 && y == 1)) break;
            x = std::max(1u, x / 2);
            y = std::max(1u, y / 2);
        }
        if (n > 512ull * 1024 * 1024 - allocated) throw std::runtime_error("Graph exceeds 512 MiB texture budget");
        allocated += n;
    }
    ComPtr<ID3D11Buffer> constant(UINT bytes) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = bytes;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> b;
        check(dev->CreateBuffer(&d, nullptr, &b), "Graph constant buffer");
        return b;
    }
    void require_mips(DXGI_FORMAT format) {
        UINT support = 0;
        check(dev->CheckFormatSupport(format, &support), "Format support");
        if (!(support & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN)) throw std::runtime_error("Adapter does not support automatic mip generation for this texture format");
    }
    Surface surface(UINT x, UINT y, swp::Format format, bool mips) {
        const auto dxgi = dxgi_format(format);
        UINT support = 0;
        check(dev->CheckFormatSupport(dxgi, &support), "Buffer format support");
        constexpr UINT required = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
        if ((support & required) != required) throw std::runtime_error("Adapter cannot render and sample declared buffer format");
        if (mips) require_mips(dxgi);
        budget(x, y, swp::bytes_per_pixel(format), 1, mips);
        Surface s;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = x;
        d.Height = y;
        d.MipLevels = mips ? 0u : 1u;
        d.ArraySize = 1;
        d.Format = dxgi;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
        // Both views retain the resource; the graph does not need a third reference.
        ComPtr<ID3D11Texture2D> texture;
        check(dev->CreateTexture2D(&d, nullptr, &texture), "Buffer texture");
        check(dev->CreateRenderTargetView(texture.Get(), nullptr, &s.rtv), "Buffer RTV");
        check(dev->CreateShaderResourceView(texture.Get(), nullptr, &s.srv), "Buffer SRV");
        float zero[4]{};
        ctx->ClearRenderTargetView(s.rtv.Get(), zero);
        if (mips) ctx->GenerateMips(s.srv.Get());
        return s;
    }
    Asset asset(IWICImagingFactory* f, const swp::Asset& a, bool mips) {
        auto first = decode(f, a.faces[0], (a.flags & 1) != 0);
        Asset result;
        result.w = first.w;
        result.h = first.h;
        if (a.kind == 3 && first.w != first.h) throw std::runtime_error("Cubemap faces must be square");
        UINT count = static_cast<UINT>(a.faces.size());
        budget(first.w, first.h, 4, count, mips);
        D3D11_TEXTURE2D_DESC d{};
        d.Width = first.w;
        d.Height = first.h;
        d.MipLevels = mips ? 0u : 1u;
        d.ArraySize = count;
        d.Format = (a.flags & 2) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0);
        if (mips) require_mips(d.Format);
        d.MiscFlags = (a.kind == 3 ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0) | (mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0);
        ComPtr<ID3D11Texture2D> tex;
        check(dev->CreateTexture2D(&d, nullptr, &tex), "Asset texture");
        tex->GetDesc(&d);
        auto p = std::move(first);
        for (UINT i = 0; i < count; ++i) {
            if (i != 0) p = decode(f, a.faces[i], (a.flags & 1) != 0);
            if (p.w != result.w || p.h != result.h) throw std::runtime_error("Cubemap face dimensions differ");
            ctx->UpdateSubresource(tex.Get(), D3D11CalcSubresource(0, i, d.MipLevels), nullptr, p.rgba.data(), p.w * 4, 0);
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = d.Format;
        view.ViewDimension = a.kind == 3 ? D3D11_SRV_DIMENSION_TEXTURECUBE : D3D11_SRV_DIMENSION_TEXTURE2D;
        if (a.kind == 3)
            view.TextureCube.MipLevels = d.MipLevels;
        else
            view.Texture2D.MipLevels = d.MipLevels;
        check(dev->CreateShaderResourceView(tex.Get(), &view, &result.srv), "Asset SRV");
        if (mips) ctx->GenerateMips(result.srv.Get());
        return result;
    }
    static void bind(ID3D11DeviceContext* c, UINT n, ID3D11Buffer* b) { c->PSSetConstantBuffers(n, 1, &b); }

  public:
    std::array<bool, 5> ids{};
    bool usesParameters = false, usesCursor = false, usesExposure = false;
    void set_cursor(swparam::Cursor cursor) noexcept { imageCursor = cursor; }
    unsigned lut_bakes() const { return colorLut.bake_count(); }
    Graph(ID3D11Device* d, ID3D11DeviceContext* c, UINT width, UINT height, const swp::Package& package, ImmutableGpu* cache = nullptr) : dev(d), ctx(c), w(width), h(height), sharedLuts(cache ? &cache->luts : nullptr) {
        auto plan = swp::plan(package);
        passes.reserve(package.passes.size());
        std::array<bool, 20> assetUsed{}, assetMips{};
        bool date = false, channels = false, display = false;
        // Reflect and create all shaders before allocating render targets.
        for (const auto& p : package.passes) {
            Pass q;
            q.id = p.id;
            q.channel = p.channels;
            q.binding = inspect(p, package.schema);
            usesParameters |= q.binding.parameters;
            usesCursor |= q.binding.cursor;
            usesExposure |= q.binding.exposure;
            if (q.binding.lut) budget(swcolor::lutSize, swcolor::lutSize, 8, swcolor::lutSize, false);
            date |= q.binding.date;
            channels |= q.binding.channels;
            display |= q.binding.display;
            ids[p.id] = true;
            if (cache) {
                q.shaderLease = cache->pixel(dev, p.code.data(), p.code.size());
                q.ps = *q.shaderLease;
            } else
                check(dev->CreatePixelShader(p.code.data(), p.code.size(), nullptr, &q.ps), "Graph pixel shader");
            for (unsigned i = 0; i < 4; ++i) {
                const auto& ch = p.channels[i];
                if (!ch.kind) continue;
                if (ch.kind >= 2) {
                    assetUsed[ch.index] = true;
                    assetMips[ch.index] |= ch.filter == 2;
                }
                D3D11_SAMPLER_DESC s{};
                s.Filter = ch.filter == 0 ? D3D11_FILTER_MIN_MAG_MIP_POINT : ch.filter == 1 ? D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT
                                                                                            : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                s.AddressU = s.AddressV = s.AddressW = ch.wrap ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
                s.ComparisonFunc = D3D11_COMPARISON_NEVER;
                s.MaxAnisotropy = 1;
                s.MaxLOD = ch.filter == 2 ? D3D11_FLOAT32_MAX : 0;
                check(dev->CreateSamplerState(&s, &q.sampler[i]), "Channel sampler");
            }
            passes.push_back(std::move(q));
        }
        frameCB = constant(sizeof(Frame));
        if (date) dateCB = constant(16);
        if (channels) channelCB = constant(sizeof(Channels));
        if (display) displayCB = constant(sizeof(swcolor::DisplayInfo));
        for (const auto& p : package.passes)
            if (p.id < 4) {
                auto& b = buffers[p.id];
                b.w = swp::extent(w, p.scale, p.width);
                b.h = swp::extent(h, p.scale, p.height);
                b.history = plan[p.id].history;
                b.mips = plan[p.id].mips;
                b.surface[0] = surface(b.w, b.h, p.format, b.mips);
                if (b.history) b.surface[1] = surface(b.w, b.h, p.format, b.mips);
            }
        assets.resize(package.assets.size());
        if (std::any_of(assetUsed.begin(), assetUsed.end(), [](bool b) { return b; })) {
            ComScope com;
            ComPtr<IWICImagingFactory> factory;
            check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC factory");
            for (size_t i = 0; i < assets.size(); ++i)
                if (assetUsed[i]) {
                    const auto& a = package.assets[i];
                    bool created = false;
                    auto load = [&] {created=true;return asset(factory.Get(),a,assetMips[i]); };
                    assets[i] = cache && cacheable_asset(a) ? cache->textures.get(asset_key(a, assetMips[i]), load) : std::make_shared<Asset>(load());
                    if (!created) budget(assets[i]->w, assets[i]->h, 4, static_cast<UINT>(a.faces.size()), assetMips[i]);
                }
        }
    }
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;
    void draw(Frame input, ID3D11VertexShader* vs, ID3D11RenderTargetView* image, GpuTiming* timing = nullptr, GpuTiming::Slot* slot = nullptr, swcolor::DisplayInfo display = swcolor::shader_info(swcolor::preview_display()), swparam::NativeInputs* inputs = nullptr) {
        if ((usesParameters && (!inputs || !inputs->parameters)) || (usesCursor && (!inputs || !inputs->cursorBuffer))) throw std::runtime_error("Graph inputs missing");
        struct InputScope {
            ID3D11DeviceContext* ctx;
            swparam::NativeInputs* inputs;
            ~InputScope() {
                if (inputs) inputs->unbind(ctx);
            }
        } inputScope{ctx, usesParameters || usesCursor ? inputs : nullptr};
        if (inputScope.inputs) inputScope.inputs->bind(ctx);
        if (frame == 0) {
            origin = input.t;
            input.dt = 0;
        }
        input.t -= origin;
        input.frame = frame;
        unsigned parity = frame & 1u;
        if (dateCB) {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            float date[4]{float(t.wYear), float(t.wMonth - 1), float(t.wDay), float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) * .001f};
            ctx->UpdateSubresource(dateCB.Get(), 0, nullptr, date, 0, 0);
            bind(ctx, 1, dateCB.Get());
        }
        bind(ctx, 0, frameCB.Get());
        bind(ctx, 2, channelCB.Get());
        if (displayCB && !swcolor::same_info(lastDisplay, display)) {
            ctx->UpdateSubresource(displayCB.Get(), 0, nullptr, &display, 0, 0);
            lastDisplay = display;
        }
        bind(ctx, 7, displayCB.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs, nullptr, 0);
        ID3D11ShaderResourceView* nulls[4]{};
        ID3D11SamplerState* noSamplers[4]{};
        for (auto& p : passes) {
            UINT x = w, y = h;
            ID3D11RenderTargetView* target = image;
            Surface* dest = nullptr;
            if (p.id < 4) {
                auto& b = buffers[p.id];
                x = b.w;
                y = b.h;
                dest = &b.surface[b.history ? parity : 0];
                target = dest->rtv.Get();
            }
            if (p.binding.cursor) inputs->set_cursor(ctx, swparam::pass_cursor(imageCursor, w, h, x, y));
            Frame f = input;
            f.w = float(x);
            f.h = float(y);
            ctx->UpdateSubresource(frameCB.Get(), 0, nullptr, &f, 0, 0);
            Channels chData;
            ID3D11ShaderResourceView* views[4]{};
            ID3D11SamplerState* samplers[4]{};
            for (unsigned i = 0; i < 4; ++i) {
                const auto& ch = p.channel[i];
                UINT cx = 0, cy = 0;
                samplers[i] = p.sampler[i].Get();
                if (ch.kind == 1) {
                    auto& b = buffers[ch.index];
                    auto& s = b.surface[swp::read_index(b.history ? parity : 0, b.history, ch.index, p.id)];
                    views[i] = s.srv.Get();
                    cx = b.w;
                    cy = b.h;
                    chData.time[i] = s.time;
                } else if (ch.kind >= 2) {
                    auto& a = assets[ch.index];
                    views[i] = a->srv.Get();
                    cx = a->w;
                    cy = a->h;
                }
                if (ch.kind) {
                    chData.resolution[i][0] = float(cx);
                    chData.resolution[i][1] = float(cy);
                    chData.resolution[i][2] = 1;
                }
            }
            if (p.binding.channels) ctx->UpdateSubresource(channelCB.Get(), 0, nullptr, &chData, 0, 0);
            D3D11_VIEWPORT vp{0, 0, float(x), float(y), 0, 1};
            ctx->RSSetViewports(1, &vp);
            ctx->OMSetRenderTargets(1, &target, nullptr);
            ctx->PSSetShaderResources(3, 4, views);
            ctx->PSSetSamplers(3, 4, samplers);
            if (p.binding.lut) colorLut.bind(dev, ctx, display, p.binding.lutSlot, sharedLuts);
            ctx->PSSetShader(p.ps.Get(), nullptr, 0);
            if (slot) timing->pass_start(ctx, slot, p.id);
            ctx->Draw(3, 0);
            if (slot) timing->pass_end(ctx, slot, p.id);
            if (p.binding.lut) swcolor::DisplayLut::unbind(ctx);
            ctx->PSSetShaderResources(3, 4, nulls);
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            if (dest) {
                dest->time = input.t;
                if (buffers[p.id].mips) ctx->GenerateMips(dest->srv.Get());
            }
        }
        ctx->PSSetSamplers(3, 4, noSamplers);
        bind(ctx, 0, nullptr);
        bind(ctx, 1, nullptr);
        bind(ctx, 2, nullptr);
        bind(ctx, 7, nullptr);
        ctx->PSSetShader(nullptr, nullptr, 0);
        ++frame;
    }
};
}

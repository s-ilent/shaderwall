#pragma once
#include "d3d12_graph_texture.h"
#include "d3d12_graph_replay_policy.h"
#include "d3d12_root11.h"
#include "shader_container.h"
#include "d3d12_pipeline.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_reflection.h"
#include "static_reflection.h"
#endif
namespace sw12 {
inline ComPtr<ID3D12RootSignature> graph_root(Device& gpu) {
    D3D12_ROOT_PARAMETER p[GraphLayout::blocks + 2]{};
    for (UINT i = 0; i < GraphLayout::blocks; ++i) {
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[i].Descriptor.ShaderRegister = GraphLayout::registers[i];
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_DESCRIPTOR_RANGE r[3]{};
    r[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 3, 0, 0};
    r[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 8, 0, 4};
    r[2] = {D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 4, 3, 0, 0};
    p[6].ParameterType = p[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[6].DescriptorTable = {2, r};
    p[7].DescriptorTable = {1, r + 2};
    p[6].ShaderVisibility = p[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC s[4]{};
    for (UINT i = 0; i < 4; ++i) {
        s[i].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s[i].AddressU = s[i].AddressV = s[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s[i].MaxAnisotropy = 1;
        s[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        s[i].MaxLOD = D3D12_FLOAT32_MAX;
        s[i].ShaderRegister = 8 + i;
        s[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC d{};
    d.NumParameters = 8;
    d.pParameters = p;
    d.NumStaticSamplers = 4;
    d.pStaticSamplers = s;
    ComPtr<ID3D12RootSignature> upgraded;
    if (try_wallpaper_root11(gpu, d, WallpaperRoot::Graph, upgraded)) return upgraded;
    return make_root(gpu, d);
}
struct GraphMipPipeline {
    ComPtr<ID3D12RootSignature> root;
    std::map<DXGI_FORMAT, ComPtr<ID3D12PipelineState>> states;
    std::string code;
    explicit GraphMipPipeline(Device& gpu) {
        D3D12_DESCRIPTOR_RANGE r{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER p{};
        p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p.DescriptorTable = {1, &r};
        p.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        s.MaxAnisotropy = 1;
        s.MaxLOD = 0;
        s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC d{};
        d.NumParameters = 1;
        d.pParameters = &p;
        d.NumStaticSamplers = 1;
        d.pStaticSamplers = &s;
        root = make_root(gpu, d);
        // SV_Position is at pixel centers. The source level dimensions define
        // the destination extent, including non-power-of-two and 1D tails.
        const std::string source = R"(
Texture2DArray<float4> src : register(t0);
SamplerState linearClamp : register(s0);
float4 main(float4 p:SV_Position):SV_Target {
    uint w,h,layers; src.GetDimensions(w,h,layers);
    float2 uv=p.xy/float2(max(1u,w/2),max(1u,h/2));
    return src.SampleLevel(linearClamp,float3(uv,0),0);
})";
        // This pixel shader shares one pipeline state with the renderer's vertex
        // shader, and a PSO cannot mix DXIL with DXBC. The DXC build compiles the
        // vertex shader as vs_6_0, so a D3DCompile'd mip pass would fail PSO
        // creation with E_INVALIDARG for every graph whose channels ask for mipmaps.
#ifdef SW_DXC_EXPERIMENT
        code = swdxc::runtime().compile(source, "ps_6_0");
#else
        code = compile_bytes(source, "ps_5_0");
#endif
    }
    void add(Device& gpu, const std::string& vs, DXGI_FORMAT fmt) {
        if (!states.count(fmt)) states.emplace(fmt, single_pipeline(gpu, root.Get(), vs, code, fmt));
    }
    void record(ID3D12GraphicsCommandList* list, GraphTexture& tex) {
        if (tex.levels > 1) tex.mips(list, root.Get(), states.at(tex.format).Get());
    }
};
// Device-local immutable resources; one render thread and one direct queue.
struct GraphShared {
    using Pipeline = ComPtr<ID3D12PipelineState>;
    ComPtr<ID3D12RootSignature> root;
    swimmutable::Cache<Pipeline> pipelines;
    swimmutable::Cache<GraphTexture> assets;
    std::weak_ptr<GraphMipPipeline> mipper;
    ID3D12RootSignature* signature(Device& gpu) {
        if (!root) root = graph_root(gpu);
        return root.Get();
    }
    std::shared_ptr<Pipeline> acquire(Device& gpu, const std::string& vs, const std::string& ps, DXGI_FORMAT fmt) {
        auto* sig = signature(gpu);
        std::string key(reinterpret_cast<const char*>(&fmt), sizeof(fmt));
        const auto vertexBytes = vs.size();
        key.append(reinterpret_cast<const char*>(&vertexBytes), sizeof(vertexBytes));
        key += vs;
        key += ps;
        return pipelines.get(std::move(key), [&] { return single_pipeline(gpu, sig, vs, ps, fmt); });
    }
    std::shared_ptr<GraphMipPipeline> acquire_mipper(Device& gpu) {
        if (auto old = mipper.lock()) return old;
        auto next = std::make_shared<GraphMipPipeline>(gpu);
        mipper = next;
        return next;
    }
};
class Graph12 {
    Device& gpu;
    UINT w, h;
    struct Buffer {
        std::array<std::unique_ptr<GraphTexture>, 2> tex;
        bool history = false;
    };
    struct Pass {
        UINT id;
        std::array<swp::Channel, 4> channels;
        swgraph::Binding binding;
        std::shared_ptr<GraphShared::Pipeline> pipeline;
    };
    std::array<Buffer, 4> buffers;
    std::vector<std::shared_ptr<GraphTexture>> assets;
    GraphShared local;
    GraphShared& shared;
    std::vector<Pass> passes;
    ComPtr<ID3D12RootSignature> root;
    std::shared_ptr<GraphMipPipeline> mipper;
    std::string imageCode;
    GraphHeap descriptors, samplers;
    ComPtr<ID3D12Resource> upload;
    unsigned char* mapped = nullptr;
    uint32_t frame = 0;
    float origin = 0;
    bool initialized = false, hasHistory = false;
    GraphBudget budget;
    void prepare_mips(GraphTexture& tex, const std::string& vs) {
        if (tex.levels == 1) return;
        if (!mipper) mipper = shared.acquire_mipper(gpu);
        mipper->add(gpu, vs, tex.format);
    }
    void generate(ID3D12GraphicsCommandList* list, GraphTexture& tex) {
        if (tex.levels > 1) mipper->record(list, tex);
    }
    void null_srv(UINT offset, bool lut = false) {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (lut) {
            d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
            d.Texture3D.MipLevels = 1;
        } else {
            d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            d.Texture2D.MipLevels = 1;
        }
        gpu.device->CreateShaderResourceView(nullptr, &d, descriptors.cpu(offset));
    }

  public:
    swgraph::Binding bindings{};
    std::array<bool, 5> ids{};
#ifdef SW_DXC_EXPERIMENT
    bool immutable = true;
#endif
    Graph12(Device& device, UINT width, UINT height, const swp::Package& package, const std::string& vs, DXGI_FORMAT imageFormat, GraphShared* cache = nullptr) : gpu(device), w(width), h(height), shared(cache ? *cache : local) {
        root = shared.signature(gpu);
        const auto plan = swp::plan(package);
        std::array<bool, 20> used{}, mips{};
        // Validate all shaders and create PSOs before allocating graph textures.
        for (const auto& p : package.passes) {
            const auto kind = swshader::container(p.code);
            swgraph::Binding binding;
#ifdef SW_DXC_EXPERIMENT
            if (kind == swshader::Container::Dxil) {
                const auto inspected = swdxc::inspect(p.code, &package.schema, &p);
                swdxc::require_supported(inspected, gpu.device.Get());
                binding = inspected.binding;
                immutable &= inspected.immutable;
            } else
#endif
            {
                if (kind != swshader::Container::Dxbc) throw std::runtime_error("D3D12 graph requires supported shader bytecode");
                binding = swgraph::inspect(p, package.schema);
#ifdef SW_DXC_EXPERIMENT
                immutable &= swstatic::is_static(p.code.data(), p.code.size(), true, binding.parameters);
                for (const auto& ch : p.channels)
                    if (ch.kind == 1 && ch.index >= p.id) immutable = false;
#endif
            }
            Pass q{p.id, p.channels, binding, {}};
            q.pipeline = shared.acquire(gpu, vs, p.code, p.id == 4 ? imageFormat : swgraph::dxgi_format(p.format));
            ids[p.id] = true;
            bindings.date |= q.binding.date;
            bindings.parameters |= q.binding.parameters;
            bindings.cursor |= q.binding.cursor;
            bindings.display |= q.binding.display;
            bindings.exposure |= q.binding.exposure;
            if (q.binding.lut) {
                bindings.lut = true;
                bindings.lutSlot = q.binding.lutSlot;
                budget.add(swcolor::lutSize, swcolor::lutSize, 8, swcolor::lutSize, false);
            }
            if (p.id == 4) imageCode = p.code;
            for (const auto& c : p.channels)
                if (c.kind >= 2) {
                    used[c.index] = true;
                    mips[c.index] |= c.filter == 2;
                }
            passes.push_back(std::move(q));
        }
        for (const auto& p : package.passes)
            if (p.id < 4) {
                auto& b = buffers[p.id];
                b.history = plan[p.id].history;
                hasHistory |= b.history;
                const auto x = swp::extent(w, p.scale, p.width), y = swp::extent(h, p.scale, p.height);
                for (UINT i = 0; i < (b.history ? 2u : 1u); ++i) {
                    budget.add(x, y, swp::bytes_per_pixel(p.format), 1, plan[p.id].mips);
                    b.tex[i] = std::make_unique<GraphTexture>(gpu, x, y, 1, swgraph::dxgi_format(p.format), plan[p.id].mips, false);
                    prepare_mips(*b.tex[i], vs);
                }
            }
        assets.resize(package.assets.size());
        if (std::any_of(used.begin(), used.end(), [](bool b) { return b; })) {
            swgraph::ComScope com;
            ComPtr<IWICImagingFactory> factory;
            require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "D3D12 graph WIC factory");
            for (size_t i = 0; i < assets.size(); ++i)
                if (used[i]) {
                    const auto& a = package.assets[i];
                    const auto n = static_cast<UINT>(a.faces.size());
                    bool created = false;
                    auto load = [&] {
                        auto first = swgraph::decode(factory.Get(), a.faces[0], (a.flags & 1) != 0);
                        if (a.kind == 3 && first.w != first.h) throw std::runtime_error("Cubemap faces must be square");
                        budget.add(first.w, first.h, 4, n, mips[i]);
                        GraphTexture tex(gpu, first.w, first.h, n, (a.flags & 2) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, mips[i], true);
                        tex.upload_faces(gpu, factory.Get(), a, std::move(first));
                        created = true;
                        return tex;
                    };
                    assets[i] = swgraph::cacheable_asset(a) ? shared.assets.get(swgraph::asset_key(a, mips[i]), load) : std::make_shared<GraphTexture>(load());
                    if (!created) budget.add(assets[i]->w, assets[i]->h, 4, n, mips[i]);
                    prepare_mips(*assets[i], vs);
                }
        }
        descriptors = GraphHeap(gpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, GraphLayout::frames * GraphLayout::passes * 8, true);
        samplers = GraphHeap(gpu, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, GraphLayout::passes * 4, true);
        for (const auto& p : passes)
            for (UINT i = 0; i < 4; ++i) {
                const auto& c = p.channels[i];
                D3D12_SAMPLER_DESC s{};
                s.Filter = c.filter == 0 ? D3D12_FILTER_MIN_MAG_MIP_POINT : c.filter == 1 ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT
                                                                                          : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
                s.AddressU = s.AddressV = s.AddressW = c.wrap ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
                s.MaxAnisotropy = 1;
                s.MaxLOD = c.filter == 2 ? D3D12_FLOAT32_MAX : 0;
                gpu.device->CreateSampler(&s, samplers.cpu(p.id * 4 + i));
            }
        upload = buffer(gpu, GraphLayout::bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* raw = nullptr;
        const D3D12_RANGE noRead{0, 0};
        require(upload->Map(0, &noRead, &raw), "D3D12 graph constants map");
        mapped = static_cast<unsigned char*>(raw);
        std::memset(mapped, 0, GraphLayout::bytes);
    }
    ~Graph12() {
        if (mapped) upload->Unmap(0, nullptr);
    }
    Graph12(const Graph12&) = delete;
    Graph12& operator=(const Graph12&) = delete;
    std::shared_ptr<GraphShared::Pipeline> prepare_image(const std::string& vs, DXGI_FORMAT fmt) { return shared.acquire(gpu, vs, imageCode, fmt); }
    void replace_image(std::shared_ptr<GraphShared::Pipeline> p) noexcept { passes.back().pipeline = std::move(p); }
    void initialize(ID3D12GraphicsCommandList* list) {
        if (initialized) return;
        for (auto& b : buffers)
            for (auto& t : b.tex)
                if (t) t->initialize(list);
        // A package may contain duplicate immutable assets. Record each once,
        // even if multiple asset indices resolve to the same cache entry.
        for (size_t i = 0; i < assets.size(); ++i)
            if (assets[i] && assets[i]->publication.needs_recording()) {
                bool duplicate = false;
                for (size_t j = 0; j < i; ++j) duplicate |= assets[j] == assets[i];
                if (!duplicate) {
                    assets[i]->initialize(list);
                    generate(list, *assets[i]);
                }
            }
    }
    void submitted(uint64_t fence) noexcept {
        if (!initialized) {
            for (auto& a : assets)
                if (a) a->submitted(fence);
            initialized = true;
        }
        ++frame;
    }
    void collect(uint64_t completed) noexcept {
        for (auto& a : assets)
            if (a) a->collect(completed);
    }
    bool replay_initialized() const noexcept { return initialized; }
    unsigned replay_parity() const noexcept { return graph_replay_parity(hasHistory, frame); }
    unsigned replay_pass_mask() const noexcept {
        unsigned mask = 0;
        for (unsigned i = 0; i < ids.size(); ++i)
            if (ids[i]) mask |= 1u << i;
        return mask;
    }
    // A null list is a constants-only update for a matching, already-recorded
    // slot/parity. The caller must have verified the cache key and slot fence.
    void refresh_replay(UINT slot, swgraph::Frame input, const swcolor::DisplayInfo& display,
        const std::vector<swparam::Slot>& values, swparam::Cursor cursor) {
        if (!initialized) throw std::logic_error("Uninitialized graph replay");
        record(nullptr, slot, input, {}, display, values, cursor, nullptr);
    }
    void record(ID3D12GraphicsCommandList* list, UINT slot, swgraph::Frame input, D3D12_CPU_DESCRIPTOR_HANDLE image,
        const swcolor::DisplayInfo& display, const std::vector<swparam::Slot>& values, swparam::Cursor cursor, const Lut* lut, Timing* timing = nullptr, int query = -1) {
        if (frame == 0) {
            origin = input.t;
            input.dt = 0;
        }
        input.t -= origin;
        input.frame = frame;
        float date[4]{};
        if (bindings.date) {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            date[0] = float(t.wYear);
            date[1] = float(t.wMonth - 1);
            date[2] = float(t.wDay);
            date[3] = float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) * .001f;
        }
        for (auto& p : passes) {
            UINT x = w, y = h;
            auto target = image;
            GraphTexture* dest = nullptr;
            if (p.id < 4) {
                auto& b = buffers[p.id];
                dest = b.tex[b.history ? (frame & 1u) : 0].get();
                x = dest->w;
                y = dest->h;
                target = dest->rtv.cpu(0);
            }
            const UINT base = (slot * GraphLayout::passes + p.id) * 8;
            swgraph::Channels channels{};
            for (UINT i = 0; i < 4; ++i) {
                const auto& c = p.channels[i];
                GraphTexture* t = nullptr;
                if (c.kind == 1) {
                    auto& b = buffers[c.index];
                    t = b.tex[swp::read_index(b.history ? (frame & 1u) : 0, b.history, c.index, p.id)].get();
                    channels.time[i] = t->time;
                } else if (c.kind >= 2)
                    t = assets[c.index].get();
                if (t) {
                    if (t == dest) throw std::logic_error("Graph feedback read/write alias");
                    if (list) gpu.device->CopyDescriptorsSimple(1, descriptors.cpu(base + i), t->srv.cpu(0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                    channels.resolution[i][0] = float(t->w);
                    channels.resolution[i][1] = float(t->h);
                    channels.resolution[i][2] = 1;
                } else if (list)
                    null_srv(base + i);
            }
            for (UINT i = 0; list && i < 4; ++i) {
                if (p.binding.lut && lut && p.binding.lutSlot == 8 + i) {
                    D3D12_SHADER_RESOURCE_VIEW_DESC d{};
                    d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
                    d.Texture3D.MipLevels = 1;
                    gpu.device->CreateShaderResourceView(lut->texture.Get(), &d, descriptors.cpu(base + 4 + i));
                } else
                    null_srv(base + 4 + i, true);
            }
            auto data = input;
            data.w = float(x);
            data.h = float(y);
            const auto passCursor = swparam::pass_cursor(cursor, w, h, x, y);
            GraphLayout::write(mapped, slot, p.id, 0, &data, sizeof(data));
            GraphLayout::write(mapped, slot, p.id, 1, date, sizeof(date));
            GraphLayout::write(mapped, slot, p.id, 2, &channels, sizeof(channels));
            GraphLayout::write(mapped, slot, p.id, 3, values.data(), values.size() * sizeof(swparam::Slot));
            GraphLayout::write(mapped, slot, p.id, 4, &passCursor, sizeof(passCursor));
            GraphLayout::write(mapped, slot, p.id, 5, &display, sizeof(display));
            // Graph replay retains the early-out: a pass with no list only advances time.
            if (!list) {
                if (dest) dest->time = input.t;
                continue;
            }
            if (dest) graph_transition(list, dest->texture.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            ID3D12DescriptorHeap* heaps[]{descriptors.heap.Get(), samplers.heap.Get()};
            list->SetDescriptorHeaps(2, heaps);
            list->SetGraphicsRootSignature(root.Get());
            list->SetPipelineState(p.pipeline->Get());
            for (UINT i = 0; i < GraphLayout::blocks; ++i) list->SetGraphicsRootConstantBufferView(i, upload->GetGPUVirtualAddress() + GraphLayout::offset(slot, p.id, i));
            list->SetGraphicsRootDescriptorTable(6, descriptors.gpu_handle(base));
            list->SetGraphicsRootDescriptorTable(7, samplers.gpu_handle(p.id * 4));
            graph_target(list, target, x, y);
            if (timing) timing->pass_start(list, query, p.id);
            list->DrawInstanced(3, 1, 0, 0);
            if (timing) timing->pass_end(list, query, p.id);
            if (dest) {
                dest->time = input.t;
                graph_transition(list, dest->texture.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                generate(list, *dest);
            }
        }
    }
};
}

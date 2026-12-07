#pragma once
// Experimental single-output renderer. The application loop and shader ABI
// remain owned by ShaderWall, not by this backend.
#include "d3d12_surface.h"
#include "d3d12_timing.h"
#include "shader_container.h"
#include "d3d12_native_layout.h"
#include "d3d12_frame_leases.h"
#include "d3d12_lut.h"
#include "d3d12_graph.h"
#include <climits>

namespace sw12 {
inline ComPtr<IDXGIAdapter1> monitor_adapter(const std::wstring& name) {
    ComPtr<IDXGIFactory1> factory;
    require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "D3D12 monitor factory");
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        auto hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        require(hr, "D3D12 monitor adapter");
        for (UINT j = 0;; ++j) {
            ComPtr<IDXGIOutput> output;
            hr = adapter->EnumOutputs(j, &output);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            require(hr, "D3D12 monitor output");
            DXGI_OUTPUT_DESC desc{};
            require(output->GetDesc(&desc), "D3D12 monitor description");
            if (desc.AttachedToDesktop && name == desc.DeviceName) return adapter;
        }
    }
    throw std::runtime_error("No D3D12 adapter for selected monitor");
}
inline ComPtr<ID3D12RootSignature> single_root(Device& gpu, bool useLut) {
    D3D12_ROOT_PARAMETER p[NativeLayout::Count + 1]{};
    for (UINT i = 0; i < NativeLayout::Count; ++i) {
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        p[i].Descriptor.ShaderRegister = NativeLayout::registers[i];
    }
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    range.BaseShaderRegister = 8;
    p[NativeLayout::Count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[NativeLayout::Count].DescriptorTable = {1, &range};
    p[NativeLayout::Count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (UINT i = 0; i < 2; ++i) {
        auto& sampler = samplers[i];
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderRegister = 8 + i;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = NativeLayout::Count + (useLut ? 1u : 0u);
    desc.pParameters = p;
    desc.NumStaticSamplers = useLut ? 2u : 0u;
    desc.pStaticSamplers = useLut ? samplers : nullptr;
    return make_root(gpu, desc);
}
struct SingleRenderer {
    using SurfaceFormat = swcolor::SurfaceFormat;
    Device gpu;
    ComPtr<ID3D12Device> dev;
    DXGI_ADAPTER_DESC desc{};
    ComPtr<IDXGIAdapter3> memoryAdapter;
    UINT w, h;
    SurfaceFormat surface, requestedSurface;
    HANDLE ready = nullptr;
    swstatic::Latch cadence;
    std::unique_ptr<Timing> timing;
    std::unique_ptr<Surface> chain;
    std::unique_ptr<Composition> composition;
    std::array<std::unique_ptr<Frame>, Surface::count> frames;
    Event slotEvent;
    uint64_t armed = 0, last = 0;
    ComPtr<ID3D12RootSignature> root, lutRoot;
    using Pipeline = ComPtr<ID3D12PipelineState>;
    std::shared_ptr<Pipeline> pipeline;
    std::shared_ptr<Graph12> graph;
    swimmutable::Cache<Pipeline> pipelines;
    LutCache lutCache;
    std::shared_ptr<Lut> lut;
    std::shared_ptr<LutBaker> baker;
    struct InFlight {
        std::shared_ptr<Pipeline> pipeline;
        std::shared_ptr<Lut> lut;
        std::shared_ptr<LutBaker> baker;
        std::shared_ptr<Graph12> graph;
    };
    FrameLeases<InFlight, Surface::count> leases;
    unsigned lutBakes = 0;
    ComPtr<ID3D12Resource> upload;
    unsigned char* mapped = nullptr;
    std::string vertex, pixel;
    swparam::Schema schema;
    std::vector<swparam::Slot> values;
    swparam::Cursor cursor{};
    shader_source::Bindings bindings;
    swcolor::DisplayInfo displayInfo = swcolor::shader_info(swcolor::describe({}));
    double exposureEV = 0;
    bool submittedWork = false, debugEnabled = false;
    static_assert(NativeLayout::alignment == D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    static_assert(NativeLayout::frameCount == Surface::count);
    static_assert(swparam::maxParams * sizeof(swparam::Slot) <= NativeLayout::alignment);
    static_assert(sizeof(Constants) == 32 && sizeof(swparam::Cursor) == 16 && sizeof(swcolor::DisplayInfo) == 32);

    SingleRenderer(HWND hwnd, UINT width, UINT height, UINT outputW, UINT outputH, bool instrument, SurfaceFormat format, const std::wstring& monitor, bool adaptive, bool debug)
        : gpu(monitor_adapter(monitor).Get(), false, debug), dev(gpu.device), w(width), h(height), surface(format), requestedSurface(format), debugEnabled(debug) {
        require(gpu.adapter->GetDesc(&desc), "D3D12 adapter description");
        if (instrument) gpu.adapter.As(&memoryAdapter);
        chain = std::make_unique<Surface>(gpu, w, h, format);
        surface = chain->actual;
        ready = chain->ready;
        root = single_root(gpu, false);
        vertex = compile_bytes(swnative::vertexSource, "vs_5_0");
        for (auto& frame : frames) frame = std::make_unique<Frame>(gpu);
        upload = buffer(gpu, NativeLayout::bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (instrument || adaptive) timing = std::make_unique<Timing>(gpu);
        composition = std::make_unique<Composition>(hwnd, *chain, w, h, outputW, outputH);
        const D3D12_RANGE noRead{0, 0};
        void* ptr = nullptr;
        require(upload->Map(0, &noRead, &ptr), "D3D12 native constants map");
        mapped = static_cast<unsigned char*>(ptr);
        std::memset(mapped, 0, NativeLayout::bytes);
        std::wcout << L"D3D12 experimental adapter: " << desc.Description << L'\n';
    }
    ~SingleRenderer() {
        try {
            if (submittedWork) gpu.wait(gpu.signal());
        } catch (const std::exception& e) {
            std::cerr << "D3D12 teardown: " << e.what() << '\n';
        }
        if (mapped) upload->Unmap(0, nullptr);
        composition.reset();
    }
    // Debug runs are not benchmark runs. Drain before checking messages so
    // asynchronous validation errors are included in the final result.
    void verify_debug() {
        if (!debugEnabled) return;
        if (submittedWork) gpu.wait(gpu.signal());
        ComPtr<ID3D12InfoQueue> info;
        require(dev.As(&info), "D3D12 debug info queue");
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i) {
            SIZE_T bytes = 0;
            require(info->GetMessage(i, nullptr, &bytes), "D3D12 debug message size");
            std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            require(info->GetMessage(i, message, &bytes), "D3D12 debug message");
            if (message->Severity == D3D12_MESSAGE_SEVERITY_ERROR || message->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION)
                throw std::runtime_error(message->pDescription);
        }
        std::cout << "D3D12 debug queue: no error/corruption messages before teardown\n";
    }
    SingleRenderer(const SingleRenderer&) = delete;
    SingleRenderer& operator=(const SingleRenderer&) = delete;
    static DXGI_FORMAT target_format(const Surface& s) { return s.buffers[0]->GetDesc().Format; }
    void collect_completed() noexcept {
        if (leases.pending() || graph) {
            const auto completed = gpu.fence->GetCompletedValue();
            if (graph) graph->collect(completed);
            leases.collect(completed);
        }
    }
    bool needs_frame(bool continuous = false) noexcept {
        collect_completed();
        return cadence.needs_frame(continuous);
    }
    ID3D12RootSignature* graphics_root(bool useLut) {
        if (!useLut) return root.Get();
        if (!lutRoot) lutRoot = single_root(gpu, true);
        return lutRoot.Get();
    }
    std::shared_ptr<Pipeline> acquire_pipeline(const std::string& code, DXGI_FORMAT format, bool useLut) {
        auto* signature = graphics_root(useLut);
        // The vertex shader and root layouts are fixed for this device. Exact
        // pixel bytecode and RTV format identify the remaining PSO state.
        std::string key(reinterpret_cast<const char*>(&format), sizeof(format));
        key.push_back(useLut ? 1 : 0);
        key += code;
        return pipelines.get(std::move(key), [&] { return single_pipeline(gpu, signature, vertex, code, format); });
    }
    std::shared_ptr<Lut> acquire_lut(const swcolor::DisplayInfo& info, const shader_source::Bindings& binding) {
        if (!binding.lut) return {};
        const auto key = swcolor::lut_bake_target(info, binding.lutSlot);
        if (lut && swcolor::same_lut_bake_target(lut->key, key)) return lut;
        return lutCache.acquire(gpu, info, binding.lutSlot);
    }
    double vram() const {
        DXGI_QUERY_VIDEO_MEMORY_INFO i{};
        return memoryAdapter && SUCCEEDED(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &i)) ? double(i.CurrentUsage) / 1048576. : na();
    }
    bool uses_cursor() const noexcept { return bindings.cursor; }
    void set_cursor(swparam::Cursor next) {
        if (!bindings.cursor) return;
        if (next.valid != 1 || !std::isfinite(next.x) || !std::isfinite(next.y) || next.x < 0 || next.y < 0 || next.x >= float(w) || next.y >= float(h)) next = {};
        next.buttons &= 7u;
        cursor = next;
    }
    bool set_parameters(const swparam::Overrides& overrides) {
        auto packed = swparam::pack_overrides(schema, overrides);
        bool changed = packed.size() != values.size();
        for (size_t i = 0; !changed && i < packed.size(); ++i) changed = packed[i].words != values[i].words;
        if (changed) {
            values.swap(packed);
            cadence.presented = false;
        }
        return changed;
    }
    bool sync_exposure() {
        const auto bits = bindings.exposure ? swexposure::gain_delta_bits(exposureEV) : 0u;
        if (displayInfo.padding[1] == bits) return false;
        displayInfo.padding[1] = bits;
        cadence.presented = false;
        return true;
    }
    bool set_exposure(double ev) {
        if (!swexposure::valid(ev)) throw std::runtime_error("Wallpaper exposure must be -4..2 EV");
        exposureEV = ev;
        if ((pipeline || graph) && !bindings.exposure && ev != 0) std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
        return sync_exposure();
    }
    void set_display(const swcolor::DisplayDescription& d) {
        auto next = swcolor::shader_info(d);
        next.padding[1] = displayInfo.padding[1];
        next.encoding = swcolor::surface_encoding(surface);
        if (swcolor::same_info(next, displayInfo)) return;
        auto nextLut = acquire_lut(next, bindings);
        displayInfo = next;
        lut = std::move(nextLut);
        cadence.presented = false;
    }
    // All replacement resources are prepared before changing the composition
    // visual. The single-output prototype drains only on reconfiguration.
    bool apply_presentation(const swcolor::Presentation& target, UINT outputW, UINT outputH) {
        (void)outputW;
        (void)outputH;
        const auto request = target.format();
        const bool changed = request != requestedSurface;
        if (changed) {
            auto candidate = std::make_unique<Surface>(gpu, w, h, swcolor::surface_attempt(requestedSurface, surface, request));
            auto nextPipeline = graph ? std::shared_ptr<Pipeline>{} : acquire_pipeline(pixel, target_format(*candidate), bindings.lut);
            auto nextImage = graph ? graph->prepare_image(vertex, target_format(*candidate)) : Pipeline{};
            auto nextDisplay = swcolor::shader_info(target.display);
            nextDisplay.padding[1] = displayInfo.padding[1];
            nextDisplay.encoding = swcolor::surface_encoding(candidate->actual);
            auto nextLut = acquire_lut(nextDisplay, bindings);
            // Presentation owns old buffers outside our fence timeline; keep
            // the conservative drain for surface changes, not shader reloads.
            if (submittedWork) gpu.wait(gpu.signal());
            collect_completed();
            try {
                require(composition->visual->SetContent(candidate->swap.Get()), "D3D12 replacement content");
                require(composition->device->Commit(), "D3D12 replacement commit");
            } catch (...) {
                const auto content = composition->visual->SetContent(chain->swap.Get());
                const auto commit = composition->device->Commit();
                if (FAILED(content) || FAILED(commit)) throw std::runtime_error("D3D12 cannot restore composition after failed replacement");
                throw;
            }
            chain.swap(candidate);
            pipeline.swap(nextPipeline);
            if (graph) graph->replace_image(std::move(nextImage));
            displayInfo = nextDisplay;
            lut = std::move(nextLut);
            surface = chain->actual;
            requestedSurface = request;
            ready = chain->ready;
            cadence.presented = false;
        }
        set_display(target.display);
        return changed;
    }
    void install(std::string code, swparam::Schema nextSchema, const swparam::Overrides& overrides, bool native) {
        if (swshader::container(code) != swshader::Container::Dxbc) throw std::runtime_error("D3D12 single-output experiment requires SM5 DXBC");
        const auto nextBindings = shader_source::inspect_bindings(code, native ? &nextSchema : nullptr);
        if (!native && !overrides.empty()) throw std::runtime_error("Shader parameters require native HLSL in this experiment");
        auto nextValues = swparam::pack_overrides(nextSchema, overrides);
        collect_completed();
        auto nextPipeline = acquire_pipeline(code, target_format(*chain), nextBindings.lut);
        auto nextLut = acquire_lut(displayInfo, nextBindings);
        auto nextBaker = nextBindings.lut ? lutCache.acquire_baker(gpu) : std::shared_ptr<LutBaker>{};
        const bool isStatic = swstatic::is_static(code.data(), code.size(), false, nextBindings.parameters);
        // A failed compile, reflection or PSO creation never replaces the old shader.
        // The old PSO, texture, descriptor heap and compute pipeline remain
        // owned by their submitted frame slots until GPU completion.
        graph.reset();
        pixel.swap(code);
        pipeline.swap(nextPipeline);
        lut = std::move(nextLut);
        baker = std::move(nextBaker);
        schema = std::move(nextSchema);
        values.swap(nextValues);
        bindings = nextBindings;
        cursor = {};
        sync_exposure();
        if (!bindings.exposure && exposureEV != 0) std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
        cadence.loaded(isStatic);
        std::cout << (isStatic ? "Shader cadence: static (render once)\n" : "Shader cadence: continuous\n");
    }
    void load_text(const std::string& source, const swparam::Overrides& overrides = {}) {
        auto metadata = swcolor::authored_metadata(source);
        auto code = compile_bytes(swnative::wrap(source, metadata), "ps_5_0");
        install(std::move(code), std::move(metadata.schema), overrides, true);
    }
    void load_prepared(const shader_source::Loaded& shader, const swparam::Overrides& overrides = {}) {
        if (shader.type == shader_source::Kind::Hlsl) {
            load_text(shader.source, overrides);
            return;
        }
        if (shader.type == shader_source::Kind::Package || shader.type == shader_source::Kind::Graph) {
            if (shader.type == shader_source::Kind::Graph && !shader.hasGraph) throw std::runtime_error("Missing compiled graph");
            const auto package = shader.type == shader_source::Kind::Package ? swp::parse(shader.source) : shader.graphPackage;
            auto nextSchema = package.schema;
            auto nextValues = swparam::pack_overrides(nextSchema, overrides);
            collect_completed();
            auto next = std::make_shared<Graph12>(gpu, w, h, package, vertex, target_format(*chain));
            const auto& b = next->bindings;
            const shader_source::Bindings nextBindings{b.date, b.display, b.lut, b.lutSlot, b.parameters, b.cursor, b.exposure};
            auto nextLut = acquire_lut(displayInfo, nextBindings);
            auto nextBaker = nextBindings.lut ? lutCache.acquire_baker(gpu) : std::shared_ptr<LutBaker>{};
            const bool isStatic = swstatic::package_static(package, nextBindings.parameters);
            // No GPU commands are submitted during candidate preparation.
            graph = std::move(next);
            pipeline.reset();
            pixel.clear();
            lut = std::move(nextLut);
            baker = std::move(nextBaker);
            schema = std::move(nextSchema);
            values.swap(nextValues);
            bindings = nextBindings;
            cursor = {};
            sync_exposure();
            if (!bindings.exposure && exposureEV != 0) std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
            cadence.loaded(isStatic);
            std::cout << (isStatic ? "Graph cadence: static (render once)\n" : "Graph cadence: continuous\n");
            return;
        }
        install(shader.compiled_bytes(), {}, overrides, false);
    }
    void load(const fs::path& path, const swparam::Overrides& overrides = {}) { load_prepared(shader_source::prepare(path, stopEvent), overrides); }
    // A DXGI reservation alone does not permit allocator/upload reuse. Retain
    // the reservation while waiting for the corresponding backbuffer fence.
    bool frame_ready() {
        const auto value = frames[chain->index()]->last;
        try {
            if (gpu.completed() >= value) return true;
        } catch (...) {
            if (FAILED(dev->GetDeviceRemovedReason())) return false;
            throw;
        }
        if (armed != value) {
            require(gpu.fence->SetEventOnCompletion(value, slotEvent.handle), "D3D12 frame slot event");
            armed = value;
        }
        HANDLE handles[]{stopEvent, slotEvent.handle};
        const auto result = MsgWaitForMultipleObjectsEx(2, handles, 250, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED) throw std::runtime_error("D3D12 frame slot wait failed");
        // Return to the controller to pump messages and re-evaluate suspension.
        return false;
    }
    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {
        const auto start = Clock::now();
        const UINT index = chain->index();
        auto& frame = *frames[index];
        if (!frame.begin(gpu)) throw std::runtime_error("D3D12 frame submitted without a free slot");
        collect_completed();
        auto* list = frame.list.Get();
        auto* back = chain->buffers[index].Get();
        // Capture the resources before recording; even a failed queue signal
        // must not release objects referenced by executed commands.
        leases.hold(index, {pipeline, lut, baker, graph});
        const bool bake = lut && !lut->baked;
        if (bake) baker->record(list, *lut);
        transition(list, back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (graph) graph->initialize(list);
        const int slot = timing && phase >= 0 ? timing->start(list) : -1;
        if (graph) {
            const swgraph::Frame input{data.w, data.h, data.z, data.t, data.dt, data.frame, {0, 0}};
            graph->record(list, index, input, chain->view(index), displayInfo, values, cursor, lut.get(), timing.get(), slot);
        } else {
            float date[4]{};
            if (bindings.date) {
                SYSTEMTIME t{};
                GetLocalTime(&t);
                date[0] = float(t.wYear);
                date[1] = float(t.wMonth - 1);
                date[2] = float(t.wDay);
                date[3] = float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) * .001f;
            }
            NativeLayout::write(mapped, index, &data, date, values.data(), bindings.parameters ? values.size() * sizeof(swparam::Slot) : 0, &cursor, &displayInfo);
            if (lut && !bake) lut->bind_heap(list);
            list->SetGraphicsRootSignature(graphics_root(bindings.lut));
            list->SetPipelineState(pipeline->Get());
            if (lut) list->SetGraphicsRootDescriptorTable(NativeLayout::Count, lut->gpu_handle(0));
            for (UINT i = 0; i < NativeLayout::Count; ++i)
                list->SetGraphicsRootConstantBufferView(i, upload->GetGPUVirtualAddress() + NativeLayout::offset(index, static_cast<NativeLayout::Block>(i)));
            const D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
            const D3D12_RECT rect{0, 0, LONG(w), LONG(h)};
            const auto view = chain->view(index);
            list->RSSetViewports(1, &vp);
            list->RSSetScissorRects(1, &rect);
            list->OMSetRenderTargets(1, &view, FALSE, nullptr);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->DrawInstanced(3, 1, 0, 0);
        }
        if (timing) timing->end(list, slot);
        transition(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        submittedWork = true;
        last = frame.submit(gpu);
        leases.submitted(index, last);
        if (graph) graph->submitted(last);
        if (bake) {
            lut->baked = true;
            ++lutBakes;
        }
        if (timing) timing->submitted(slot, last, data.frame, phase);
        const auto before = Clock::now();
        const auto result = chain->swap->Present(1, 0);
        check(result, "D3D12 Present");
        if (result == S_OK) cadence.presented_ok();
        if (submit) *submit = std::chrono::duration<double, std::milli>(before - start).count();
        if (present) *present = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
    }
};
}

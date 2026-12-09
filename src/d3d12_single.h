#pragma once
// Experimental single-output renderer. The application loop and shader ABI
// remain owned by ShaderWall, not by this backend.
#include "benchmark_identity.h"
#include "d3d12_surface.h"
#include "d3d12_timing.h"
#include "shader_container.h"
#include "d3d12_native_layout.h"
#include "d3d12_specialized_root_policy.h"
#include "d3d12_root11.h"
#include "d3d12_frame_leases.h"
#include "d3d12_lut.h"
#include "d3d12_graph.h"
#include <climits>
#include "d3d12_preview_policy.h"
#include "d3d12_replay_policy.h"
#include "animation_clock.h"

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
inline ComPtr<ID3D12RootSignature> single_root(Device& gpu, bool useLut, unsigned mask = NativeRootLayout::fullMask) {
    static_assert(NativeLayout::Count == NativeRootLayout::registers.size());
    static_assert(NativeLayout::registers[0] == NativeRootLayout::registers[0] &&
        NativeLayout::registers[1] == NativeRootLayout::registers[1] &&
        NativeLayout::registers[2] == NativeRootLayout::registers[2] &&
        NativeLayout::registers[3] == NativeRootLayout::registers[3] &&
        NativeLayout::registers[4] == NativeRootLayout::registers[4] &&
        NativeLayout::registers[5] == NativeRootLayout::registers[5]);
    const NativeRootLayout layout(mask, useLut);
    D3D12_ROOT_PARAMETER p[NativeLayout::Count + 1]{};
    for (UINT i = 0; i < layout.count; ++i) {
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        p[i].Descriptor.ShaderRegister = NativeLayout::registers[layout.blocks[i]];
    }
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 4;
    range.BaseShaderRegister = 8;
    p[layout.count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[layout.count].DescriptorTable = {1, &range};
    p[layout.count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[4]{};
    for (UINT i = 0; i < 4; ++i) {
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
    desc.NumParameters = layout.parameters();
    desc.pParameters = desc.NumParameters ? p : nullptr;
    desc.NumStaticSamplers = useLut ? 4u : 0u;
    desc.pStaticSamplers = useLut ? samplers : nullptr;
    ComPtr<ID3D12RootSignature> upgraded;
    if (try_wallpaper_root11(gpu, desc, WallpaperRoot::Single, upgraded)) return upgraded;
    return make_root(gpu, desc);
}
// One instance per adapter LUID. All owners are serialized on the same
// controller thread; output-local command lists never share mutable state.
struct AdapterGpu : Device {
    using Pipeline = ComPtr<ID3D12PipelineState>;
    ComPtr<ID3D12RootSignature> root, lutRoot;
    // Bounded cache; the mode is captured once for this adapter generation.
    const bool specializeNativeRoot = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_SPECIALIZED_ROOT", value, 2) == 1 && value[0] == L'1';
    }();
    // One slot per NativeRootLayout::key(): six CBV bits plus the LUT bit.
    std::array<ComPtr<ID3D12RootSignature>, 128> specializedRoots;
    std::string vertex;
    swimmutable::Cache<Pipeline> pipelines;
    LutCache lutCache;
    GraphShared graphs;
    bool debugEnabled, poisoned = false;
    static IDXGIAdapter1* configure_debug(IDXGIAdapter1* adapter, bool debug) {
        static bool enabled = false;
        if (!debug || enabled) return adapter;
        ComPtr<ID3D12Debug> layer;
        require(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "D3D12 debug layer");
        layer->EnableDebugLayer();
        enabled = true;
        return adapter;
    }
    static std::string fullscreen_vertex(Device& gpu) {
        // Direct3D 12 submits DXIL only, so even the fullscreen triangle is
        // compiled for Shader Model 6 by the pinned DXC.
#ifdef SW_DXC_EXPERIMENT
        const auto caps = swdxc::capabilities(gpu.device.Get());
        if (!caps.sm6()) throw std::runtime_error("Direct3D 12 requires Shader Model 6.0 for DXIL");
        std::cout << "DXC " << swdxc::release << ": SM=0x" << std::hex << caps.shaderModel << std::dec << " waves=" << caps.waves() << " native16=" << caps.fp16() << '\n';
        return compile_stage(swnative::vertexSource, "vs");
#else
        (void)gpu;
        throw std::runtime_error("Direct3D 12 requires the DXC runtime; this build cannot create DXIL");
#endif
    }
    explicit AdapterGpu(IDXGIAdapter1* adapter, bool debug = false, bool warp = false)
        : Device(configure_debug(adapter, debug), warp, false), root(single_root(*this, false)),
          vertex(fullscreen_vertex(*this)), debugEnabled(debug) {}
};
// Offscreen previews use the exact same shader/graph recorder, but do not own
// a DXGI swapchain or a DComp visual. One readback is outstanding at a time.
struct OffscreenTarget {
    ComPtr<ID3D12Resource> texture, readback;
    ComPtr<ID3D12DescriptorHeap> rtv;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 rowBytes = 0, bytes = 0;
    bool sampleOnly = false;
    OffscreenTarget(Device& gpu, UINT w, UINT h, bool sampled = false) : sampleOnly(sampled) {
        if (!w || !h || w > 4096 || h > 4096) throw std::runtime_error("Invalid offscreen dimensions");
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, resting_state(), nullptr, IID_PPV_ARGS(&texture)), "Offscreen render target");
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 1;
        require(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv)), "Offscreen RTV heap");
        gpu.device->CreateRenderTargetView(texture.Get(), nullptr, view());
        if (sampleOnly) return;
        gpu.device->GetCopyableFootprints(&d, 0, 1, 0, &footprint, &rows, &rowBytes, &bytes);
        if (rows != h || rowBytes != UINT64(w) * 4 || !bytes) throw std::runtime_error("Invalid offscreen footprint");
        readback = buffer(gpu, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    D3D12_RESOURCE_STATES resting_state() const noexcept { return sampleOnly ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE; }
    D3D12_CPU_DESCRIPTOR_HANDLE view() const { return rtv->GetCPUDescriptorHandleForHeapStart(); }
    void copy(ID3D12GraphicsCommandList* list) {
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = texture.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
};
struct SingleRenderer {
    using SurfaceFormat = swcolor::SurfaceFormat;
    std::shared_ptr<AdapterGpu> shared;
    Device& gpu;
    ComPtr<ID3D12Device> dev;
    DXGI_ADAPTER_DESC desc{};
    std::string monitorName, wrappedPixel;
    // Identity is scoped per benchmark phase, and one renderer can outlive a phase, so the
    // recorded marker is the scope it was written into rather than a one-shot flag.
    const std::filesystem::path* identityScope = nullptr;
    ComPtr<IDXGIAdapter3> memoryAdapter;
    UINT w, h;
    SurfaceFormat surface, requestedSurface;
    HANDLE ready = nullptr;
    swstatic::Latch cadence;
    std::shared_ptr<Timing> timing;
    bool instrumented = false, adaptive = false;
    struct CompositionLost : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    std::unique_ptr<Surface> chain;
    std::unique_ptr<OffscreenTarget> offscreen;
    bool unread = false;
    std::unique_ptr<Composition> composition;
    std::array<std::unique_ptr<Frame>, Surface::count> frames;
    Event slotEvent;
    uint64_t armed = 0, last = 0;
    UINT outputWidth, outputHeight;
    using Pipeline = ComPtr<ID3D12PipelineState>;
    std::shared_ptr<Pipeline> pipeline;
    std::shared_ptr<Graph12> graph;
    std::shared_ptr<Lut> lut;
    std::shared_ptr<LutBaker> baker;
    struct InFlight {
        std::shared_ptr<Pipeline> pipeline;
        std::shared_ptr<Lut> lut;
        std::shared_ptr<LutBaker> baker;
        std::shared_ptr<Graph12> graph;
        std::shared_ptr<Timing> timing;
    };
    FrameLeases<InFlight, Surface::count> leases;
    struct Recorded {
        ReplayPolicy policy;
        // Hold the exact recorded resources even between executions. Reset the
        // command list before releasing these references.
        std::shared_ptr<Pipeline> pipeline;
        std::shared_ptr<Lut> lut;
        std::shared_ptr<Timing> timing;
        std::shared_ptr<Graph12> graph;
    };
    std::array<Recorded, Surface::count> recorded{};
    // Command list replay is a production default. The variables now disable it, so an
    // existing script that set them to 1 keeps working and 0 turns the path off.
    static bool replay_disabled(const wchar_t* name) noexcept {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(name, value, 2) == 1 && value[0] == L'0';
    }
    bool replayEnabled = !replay_disabled(L"SHADERWALL_D3D12_REPLAY");
    bool graphReplayEnabled = !replay_disabled(L"SHADERWALL_D3D12_GRAPH_REPLAY");
    uint64_t graphReplayRecords = 0, graphReplayHits = 0, graphReplayFallbacks = 0;
    uint64_t replayRecords = 0, replayHits = 0, replayFallbacks = 0;
    Profile profile;
    void discard_recorded() {
        // Caller has drained the queue. A swapchain replacement must not keep
        // executable lists referencing the old backbuffers.
        for (UINT i = 0; i < recorded.size(); ++i) {
            if (!recorded[i].policy.valid) continue;
            frames[i]->discard(gpu);
            recorded[i] = {};
        }
    }
    unsigned lutBakes = 0;
    ComPtr<ID3D12Resource> upload;
    unsigned char* mapped = nullptr;
    const std::string& vertex;
    std::string pixel;
    swparam::Schema schema;
    std::vector<swparam::Slot> values;
    swparam::Cursor cursor{};
    // Per-instance animation state, advanced in update_native_constants(): the
    // integrated phase for iAnimTime and the independent wall clock for
    // iAnimElapsed. Both stay zero for a shader that did not opt in.
    swanim::Clock animationClock;
    swanim::SmoothedCursor smoothedCursor;
    swanim::OptIn animationOptIn{};
    swparam::Cursor latestCursor{};
    shader_source::Bindings bindings;
    NativeRootLayout nativeLayout{};
    ID3D12RootSignature* nativeRoot = nullptr; // Owned by shared adapter cache.
    swcolor::DisplayInfo displayInfo = swcolor::shader_info(swcolor::describe({}));
    double exposureEV = 0;
    bool submittedWork = false, debugEnabled = false;
    static_assert(NativeLayout::alignment == D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    static_assert(NativeLayout::frameCount == Surface::count);
    static_assert(swparam::maxParams * sizeof(swparam::Slot) <= NativeLayout::alignment);
    static_assert(sizeof(Constants) == 32 && sizeof(swparam::Cursor) == 16 && sizeof(swcolor::DisplayInfo) == 32);

    SingleRenderer(HWND hwnd, UINT width, UINT height, UINT outputW, UINT outputH, bool instrument, SurfaceFormat format, const std::wstring& monitor, bool adaptive, bool debug)
        : SingleRenderer(hwnd, width, height, outputW, outputH, instrument, format, std::make_shared<AdapterGpu>(monitor_adapter(monitor).Get(), debug), adaptive) {
        monitorName.assign(monitor.begin(), monitor.end());
    }
    SingleRenderer(HWND hwnd, UINT width, UINT height, UINT outputW, UINT outputH, bool instrument, SurfaceFormat format, std::shared_ptr<AdapterGpu> owner, bool useAdaptive, std::unique_ptr<Surface> prepared = {}, bool offscreenMode = false, bool sampled = false)
        : shared(std::move(owner)), gpu(*shared), dev(gpu.device), w(width), h(height), surface(format), requestedSurface(format),
          instrumented(instrument), adaptive(useAdaptive), outputWidth(outputW), outputHeight(outputH), vertex(shared->vertex), debugEnabled(shared->debugEnabled) {
        require(gpu.adapter->GetDesc(&desc), "D3D12 adapter description");
        if (instrument) gpu.adapter.As(&memoryAdapter);
        const bool stageOnly = bool(prepared);
        if (offscreenMode) {
            if (prepared || hwnd || format != SurfaceFormat::SDR8) throw std::runtime_error("Invalid offscreen renderer configuration");
            offscreen = std::make_unique<OffscreenTarget>(gpu, w, h, sampled);
            displayInfo = swcolor::shader_info(swcolor::preview_display());
        } else {
            chain = prepared ? std::move(prepared) : std::make_unique<Surface>(gpu, w, h, format);
            surface = chain->actual;
            ready = chain->ready;
        }
        if (stageOnly) return; // No frame resources are needed for staging shader state.
        for (UINT i = 0; i < (offscreen ? 1u : Surface::count); ++i) frames[i] = std::make_unique<Frame>(gpu);
        upload = buffer(gpu, NativeLayout::bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (instrument || adaptive) timing = std::make_shared<Timing>(gpu);
        if (hwnd) composition = std::make_unique<Composition>(hwnd, *chain, w, h, outputW, outputH);
        const D3D12_RANGE noRead{0, 0};
        void* ptr = nullptr;
        require(upload->Map(0, &noRead, &ptr), "D3D12 native constants map");
        mapped = static_cast<unsigned char*>(ptr);
        std::memset(mapped, 0, NativeLayout::bytes);
        std::wcout << L"D3D12 experimental adapter: " << desc.Description << L'\n';
    }
    ~SingleRenderer() {
        if (graphReplayEnabled && (graphReplayRecords || graphReplayHits || graphReplayFallbacks))
            std::cout << "D3D12 graph replay: recorded=" << graphReplayRecords << " reused=" << graphReplayHits
                      << " fallback=" << graphReplayFallbacks << '\n';
        profile.report();
        try {
            if (submittedWork) gpu.wait(gpu.signal());
        } catch (const std::exception& e) {
            std::cerr << "D3D12 teardown: " << e.what() << '\n';
        }
        if (replayEnabled && (replayRecords || replayHits || replayFallbacks))
            std::cout << "D3D12 replay: recorded=" << replayRecords << " reused=" << replayHits
                      << " fallback=" << replayFallbacks << '\n';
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
    DXGI_FORMAT target_format() const { return offscreen ? DXGI_FORMAT_R8G8B8A8_UNORM : target_format(*chain); }
    UINT frame_index() const { return offscreen ? 0u : chain->index(); }
    bool read_preview(std::string& pixels) {
        if (!offscreen || offscreen->sampleOnly || !unread || gpu.completed() < last) return false;
        const auto& target = *offscreen;
        D3D12_RANGE range{SIZE_T(target.footprint.Offset), SIZE_T(target.bytes)};
        void* data = nullptr;
        require(target.readback->Map(0, &range, &data), "Offscreen readback map");
        D3D12_RANGE noWrite{0, 0};
        try {
            pixels = preview_rgba(data, size_t(target.bytes), size_t(target.footprint.Offset), target.footprint.Footprint.RowPitch, w, h);
        } catch (...) {
            target.readback->Unmap(0, &noWrite);
            throw;
        }
        target.readback->Unmap(0, &noWrite);
        unread = false;
        collect_completed();
        return true;
    }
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
    ID3D12RootSignature* graphics_root(const NativeRootLayout& layout) {
        if (layout.mask == NativeRootLayout::fullMask) {
            if (!layout.lut) return shared->root.Get();
            if (!shared->lutRoot) shared->lutRoot = single_root(gpu, true);
            return shared->lutRoot.Get();
        }
        auto& root = shared->specializedRoots[layout.key()];
        if (!root) root = single_root(gpu, layout.lut, layout.mask);
        return root.Get();
    }
    std::shared_ptr<Pipeline> acquire_pipeline(const std::string& code, DXGI_FORMAT format, const NativeRootLayout& layout, ID3D12RootSignature* signature) {
        // Root mode is fixed for the adapter; the compact mask and LUT bit
        // identify the exact signature used to create this PSO.
        if (!signature) throw std::logic_error("Missing native root signature");
        std::string key(reinterpret_cast<const char*>(&format), sizeof(format));
        key.push_back(static_cast<char>(layout.key()));
        key += code;
        return shared->pipelines.get(std::move(key), [&] { return single_pipeline(gpu, signature, vertex, code, format); });
    }
    std::shared_ptr<Lut> acquire_lut(const swcolor::DisplayInfo& info, const shader_source::Bindings& binding) {
        if (!binding.lut) return {};
        const auto key = swcolor::lut_bake_target(info, binding.lutSlot);
        if (lut && swcolor::same_lut_bake_target(lut->key, key)) return lut;
        return shared->lutCache.acquire(gpu, info, binding.lutSlot);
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
        // A shader that asked for smoothing receives the eased position at draw
        // time, so the approach is time-based rather than a snap.
        if (animationOptIn.smoothedCursor) {
            latestCursor = next;
            cadence.presented = false;
            return;
        }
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
        if (swcolor::same_info(next, displayInfo) && surfaceLogged) return;
        auto nextLut = acquire_lut(next, bindings);
        displayInfo = next;
        lut = std::move(nextLut);
        cadence.presented = false;
        // Print once per transport change. This is the only place the requested versus effective
        // surface, retained format, configured colour space and luminance level are all known.
        surfaceLogged = true;
        std::cout << "D3D12 surface: " << chain->diagnostics(displayInfo.whiteNits, displayInfo.peakNits) << '\n';
        // Identity context the comparison tool needs to attribute a run to a device, output and
        // display state rather than only to a bytecode hash.
        if (swbench::active) {
            char adapter[256]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, adapter, sizeof(adapter) - 1, nullptr, nullptr);
            swbench::record("adapter.txt", adapter);
            swbench::record("monitor.txt", monitorName);
            swbench::record("extent.txt", std::to_string(outputWidth) + "x" + std::to_string(outputHeight));
            swbench::record("display.bin", std::string_view(reinterpret_cast<const char*>(&displayInfo), sizeof(displayInfo)));
            swbench::record("wrapped-vs.hlsl", swnative::vertexSource);
        }
    }
    std::string surface_diagnostics() const { return chain->diagnostics(displayInfo.whiteNits, displayInfo.peakNits); }
    bool surfaceLogged = false;
    bool presentation_changed(const swcolor::Presentation& target) const noexcept { return target.format() != requestedSurface; }
    // Stage shader state without creating a second composition target. Surface
    // replacement remains a controlled drain; ordinary shader loads never wait.
    void reconfigure(UINT width, UINT height, UINT outW, UINT outH, SurfaceFormat request,
        const shader_source::Loaded* shader, const swparam::Overrides* overrides = nullptr,
        const swcolor::DisplayDescription* display = nullptr) {
        if (offscreen) throw std::runtime_error("Offscreen renderer cannot reconfigure presentation");
        if (graph && (width != w || height != h) && !shader) throw std::runtime_error("Graph resize requires its source");
        auto candidate = std::make_unique<Surface>(gpu, width, height, swcolor::surface_attempt(requestedSurface, surface, request));
        std::unique_ptr<SingleRenderer> staged;
        auto nextDisplay = display ? swcolor::shader_info(*display) : displayInfo;
        nextDisplay.encoding = swcolor::surface_encoding(candidate->actual);
        nextDisplay.padding[1] = displayInfo.padding[1];
        std::shared_ptr<Pipeline> nextPipeline, nextImage;
        std::shared_ptr<Lut> nextLut;
        std::vector<swparam::Slot> nextValues;
        if (shader) {
            // Reuse the already-created surface instead of allocating another.
            staged = std::make_unique<SingleRenderer>(nullptr, width, height, outW, outH, false, request, shared, false, std::move(candidate));
            staged->displayInfo = nextDisplay;
            staged->exposureEV = exposureEV;
            staged->load_prepared(*shader, overrides ? *overrides : swparam::Overrides{});
            candidate = std::move(staged->chain);
        } else {
            if (graph)
                nextImage = graph->prepare_image(vertex, target_format(*candidate));
            else
                nextPipeline = acquire_pipeline(pixel, target_format(*candidate), nativeLayout, nativeRoot);
            nextLut = acquire_lut(nextDisplay, bindings);
            if (overrides) nextValues = swparam::pack_overrides(schema, *overrides);
        }
        // Signal after the last Present, not merely after the last draw.
        if (submittedWork) gpu.wait(gpu.signal());
        collect_completed();
        discard_recorded();
        auto transform = [](UINT x, UINT y, UINT ox, UINT oy) { D2D_MATRIX_3X2_F m{}; m._11=float(ox)/x; m._22=float(oy)/y; return m; };
        try {
            require(composition->visual->SetContent(candidate->swap.Get()), "D3D12 replacement content");
            require(composition->visual->SetTransform(transform(width, height, outW, outH)), "D3D12 replacement transform");
            require(composition->device->Commit(), "D3D12 replacement commit");
        } catch (...) {
            const auto content = composition->visual->SetContent(chain->swap.Get());
            const auto matrix = composition->visual->SetTransform(transform(w, h, outputWidth, outputHeight));
            const auto commit = composition->device->Commit();
            if (FAILED(content) || FAILED(matrix) || FAILED(commit)) throw CompositionLost("D3D12 cannot restore composition after failed replacement");
            throw;
        }
        chain.swap(candidate);
        w = width;
        h = height;
        outputWidth = outW;
        outputHeight = outH;
        surface = chain->actual;
        requestedSurface = request;
        ready = chain->ready;
        if (staged) {
            pipeline.swap(staged->pipeline);
            graph.swap(staged->graph);
            lut.swap(staged->lut);
            baker.swap(staged->baker);
            swbench::pixel(staged->pixel);
            pixel.swap(staged->pixel);
            std::swap(schema, staged->schema);
            values.swap(staged->values);
            bindings = staged->bindings;
            nativeLayout = staged->nativeLayout;
            nativeRoot = staged->nativeRoot;
            cursor = {};
            cadence = staged->cadence;
            displayInfo = staged->displayInfo;
        } else {
            if (graph)
                graph->replace_image(std::move(nextImage));
            else
                pipeline.swap(nextPipeline);
            lut = std::move(nextLut);
            displayInfo = nextDisplay;
            if (overrides) values.swap(nextValues);
        }
        cursor = {};
        cadence.presented = false;
    }
    bool apply_presentation(const swcolor::Presentation& target, UINT outputW, UINT outputH) {
        const bool changed = presentation_changed(target);
        if (changed)
            reconfigure(w, h, outputW, outputH, target.format(), nullptr, nullptr, &target.display);
        else
            set_display(target.display);
        return changed;
    }
    void install(std::string code, swparam::Schema nextSchema, const swparam::Overrides& overrides, bool native) {
        shader_source::Bindings nextBindings;
        bool isStatic = false;
#ifdef SW_DXC_EXPERIMENT
        // Direct3D 12 submits DXIL only. A DXBC payload is a legacy asset that
        // belongs to the Direct3D 11 renderer, so it is reported here rather
        // than handed to the driver to fail later with an opaque E_INVALIDARG.
        require_dxil(code, "pixel");
        const auto inspected = swdxc::inspect(code, native ? &nextSchema : nullptr);
        swdxc::require_supported(inspected, dev.Get());
        const auto& b = inspected.binding;
        nextBindings = {.date = b.date, .display = b.display, .lut = b.lut, .lutSlot = b.lutSlot, .parameters = b.parameters, .cursor = b.cursor, .exposure = b.exposure, .animation = inspected.animation, .frame = inspected.frame};
        isStatic = inspected.immutable;
#else
        // A build without DXC cannot produce DXIL; this is the legacy DXBC path.
        if (swshader::container(code) != swshader::Container::Dxbc) throw std::runtime_error("D3D12 requires DXBC in a build without DXC");
        nextBindings = shader_source::inspect_bindings(code, native ? &nextSchema : nullptr);
        isStatic = swstatic::is_static(code.data(), code.size(), false, nextBindings.parameters);
#endif
        if (!native && !overrides.empty()) throw std::runtime_error("Shader parameters require native HLSL in this experiment");
        auto nextValues = swparam::pack_overrides(nextSchema, overrides);
        collect_completed();
        const auto nextLayout = native_root_layout(shared->specializeNativeRoot, nextBindings.frame, nextBindings.date,
            nextBindings.parameters, nextBindings.cursor, nextBindings.animation, nextBindings.display, nextBindings.lut);
        auto* nextRoot = graphics_root(nextLayout);
        auto nextPipeline = acquire_pipeline(code, target_format(), nextLayout, nextRoot);
        auto nextLut = acquire_lut(displayInfo, nextBindings);
        auto nextBaker = nextBindings.lut ? shared->lutCache.acquire_baker(gpu) : std::shared_ptr<LutBaker>{};
        // A failed compile, reflection or PSO creation never replaces the old shader.
        // The old PSO, texture, descriptor heap and compute pipeline remain
        // owned by their submitted frame slots until GPU completion.
        graph.reset();
        swbench::pixel(code);
        pixel.swap(code);
        pipeline.swap(nextPipeline);
        lut = std::move(nextLut);
        baker = std::move(nextBaker);
        schema = std::move(nextSchema);
        values.swap(nextValues);
        bindings = nextBindings;
        nativeLayout = nextLayout;
        nativeRoot = nextRoot;
        if (shared->specializeNativeRoot)
            std::cout << "D3D12 native root: mask=" << nativeLayout.mask << " cbvs=" << nativeLayout.count
                      << " dwords=" << nativeLayout.dwords() << " lut=" << nativeLayout.lut << '\n';
        cursor = {};
        sync_exposure();
        if (!bindings.exposure && exposureEV != 0) std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
        // A shader that animates through host timing is never static, even when
        // its own reflected inputs look immutable: the host advances its phase.
        const bool hostAnimated = bindings.animation && swanim::declares_time(animationOptIn);
        cadence.loaded(!hostAnimated && isStatic);
        std::cout << (!hostAnimated && isStatic ? "Shader cadence: static (render once)\n" : "Shader cadence: continuous\n");
    }
    void load_text(const std::string& source, const swparam::Overrides& overrides = {}) {
        auto metadata = swcolor::authored_metadata(source);
        animationOptIn = metadata.animation;
        animationClock = {};
        smoothedCursor.reset();
        const auto wrapped = swnative::wrap(source, metadata);
        wrappedPixel = wrapped;
        swbench::record("wrapped-4.hlsl", wrapped);
#ifdef SW_DXC_EXPERIMENT
        auto code = compile_stage(wrapped, "ps");
#else
        auto code = compile_bytes(wrapped, "ps_5_0");
#endif
        install(std::move(code), std::move(metadata.schema), overrides, true);
    }
    void load_prepared(const shader_source::Loaded& shader, const swparam::Overrides& overrides = {}) {
        if (shader.type == shader_source::Kind::Hlsl) {
            if (shader.prewrapped) {
                // The wrapper is already in the source, and the schema comes
                // from the sidecar rather than from declarations the
                // translation does not carry.
                install(compile_stage(shader.source, "ps"), shader.schema, overrides, true);
                return;
            }
            load_text(shader.source, overrides);
            return;
        }
        if (shader.type == shader_source::Kind::Package || shader.type == shader_source::Kind::Graph) {
            if (shader.type == shader_source::Kind::Graph && !shader.hasGraph) throw std::runtime_error("Missing compiled graph");
            const auto package = shader.type == shader_source::Kind::Package ? swp::parse(shader.source) : shader.graphPackage;
            auto nextSchema = package.schema;
            auto nextValues = swparam::pack_overrides(nextSchema, overrides);
            collect_completed();
            swbench::graph(package);
            // The package holds compiled bytecode only, so the pass sources come from the graph
            // source itself and are paired with pass-N.bin by the comparison tool.
            if (shader.type == shader_source::Kind::Graph) {
                try {
                    swbench::graph_source(swg::parse_source(shader.source));
                } catch (const std::exception&) {
                }
            }
            auto next = std::make_shared<Graph12>(gpu, w, h, package, vertex, target_format(), &shared->graphs);
            const auto& b = next->bindings;
            // Named fields, not positional: a graph reflects no b0 flag and carries no
            // host animation block, so those stay false, and a later field cannot be
            // silently shifted into the wrong member.
            const shader_source::Bindings nextBindings{.date = b.date, .display = b.display, .lut = b.lut, .lutSlot = b.lutSlot, .parameters = b.parameters, .cursor = b.cursor, .exposure = b.exposure};
            auto nextLut = acquire_lut(displayInfo, nextBindings);
            auto nextBaker = nextBindings.lut ? shared->lutCache.acquire_baker(gpu) : std::shared_ptr<LutBaker>{};
#ifdef SW_DXC_EXPERIMENT
            const bool isStatic = next->immutable;
#else
            const bool isStatic = swstatic::package_static(package, nextBindings.parameters);
#endif
            // No GPU commands are submitted during candidate preparation.
            graph = std::move(next);
            pipeline.reset();
            pixel.clear();
            lut = std::move(nextLut);
            baker = std::move(nextBaker);
            schema = std::move(nextSchema);
            values.swap(nextValues);
            bindings = nextBindings;
            nativeLayout = {};
            nativeRoot = nullptr;
            cursor = {};
            // A graph carries no host animation block, so retire any state the
            // previous single-pass shader left behind.
            animationOptIn = {};
            animationClock = {};
            smoothedCursor.reset();
            sync_exposure();
            if (!bindings.exposure && exposureEV != 0) std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
            cadence.loaded(isStatic);
            std::cout << (isStatic ? "Graph cadence: static (render once)\n" : "Graph cadence: continuous\n");
            return;
        }
        // Raw bytecode has no authored metadata, so it never carries host timing.
        animationOptIn = {};
        animationClock = {};
        smoothedCursor.reset();
        install(shader.compiled_bytes(), {}, overrides, false);
    }
    void load(const fs::path& path, const swparam::Overrides& overrides = {}) { load_prepared(shader_source::prepare(path, stopEvent, swshader::Toolchain::Dxc), overrides); }
    // A DXGI reservation alone does not permit allocator/upload reuse. Retain
    // the reservation while waiting for the corresponding backbuffer fence.
    // Nonblocking for the multi-output controller. A fence event is separate
    // from a DXGI reservation, and only armed for an output already reserved.
    bool slot_ready() {
        if (shared->poisoned) throw std::runtime_error("D3D12 adapter queue invalidated");
        return gpu.completed() >= frames[frame_index()]->last;
    }
    HANDLE slot_wait_handle() {
        const auto value = frames[frame_index()]->last;
        if (armed != value) {
            require(gpu.fence->SetEventOnCompletion(value, slotEvent.handle), "D3D12 frame slot event");
            armed = value;
        }
        return slotEvent.handle;
    }
    bool frame_ready() {
        try {
            if (slot_ready()) return true;
        } catch (...) {
            if (FAILED(dev->GetDeviceRemovedReason())) return false;
            throw;
        }
        HANDLE handles[]{stopEvent, slot_wait_handle()};
        if (MsgWaitForMultipleObjectsEx(2, handles, 250, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) throw std::runtime_error("D3D12 frame slot wait failed");
        return false;
    }
    void enable_timing() { timing = std::make_shared<Timing>(gpu); }
    void disable_timing() noexcept { timing.reset(); }
    template <class F>
    void poll_timing(F f) {
        timing->poll(gpu, f, [](int, uint64_t, unsigned, double) {});
    }
    void update_native_constants(UINT index, const Constants& data) {
        float date[4]{};
        if (bindings.date) {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            date[0] = float(t.wYear);
            date[1] = float(t.wMonth - 1);
            date[2] = float(t.wDay);
            date[3] = float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) * .001f;
        }
        // The host owns b5: the integrated phase advances by rate * dt so a rate
        // edit changes only what happens next, and the wall clock keeps its own
        // cadence for a secondary animation.
        if (bindings.animation) animationClock.advance(data.dt, animation_rate());
        if (animationOptIn.smoothedCursor) {
            // Feed the eased position, not the raw sample. An invalid sample
            // means the pointer left the surface, so it eases to centre.
            smoothedCursor.advance(latestCursor.x, latestCursor.y, data.dt, latestCursor.valid == 1);
            swparam::Cursor eased{float(smoothedCursor.x), float(smoothedCursor.y), latestCursor.buttons ? 1u : 0u, latestCursor.buttons};
            if (latestCursor.valid != 1) eased.valid = 0;
            cursor = eased;
        }
        const float animation[4]{float(animationClock.time()), float(animationClock.wall()), 0, 0};
        NativeLayout::write(mapped, index, &data, date, values.data(), bindings.parameters ? values.size() * sizeof(swparam::Slot) : 0, &cursor, animation, &displayInfo);
    }
    // The drift rate the integrated clock accumulates. It is an ordinary declared
    // parameter, so it keeps its range, presets and profile behaviour.
    double animation_rate() const {
        if (!animationOptIn.integratedTime) return 1;
        for (size_t i = 0; i < schema.parameters.size() && i < values.size(); ++i) {
            if (schema.parameters[i].key != swanim::rateKey) continue;
            uint32_t bits = values[i].words[0];
            float value;
            std::memcpy(&value, &bits, sizeof value);
            return swanim::Clock::usable(value) ? double(value) : 0;
        }
        return 1;
    }
#include "d3d12_batch_replay.inl"
    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {
        // The comparison tool expects the whole bytecode identity set in every non-idle phase, not
        // only in the phases that reload a shader, so the set is written once at first draw.
        if (swbench::active && identityScope != swbench::active) {
            identityScope = swbench::active;
            char adapter[256]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, adapter, sizeof(adapter) - 1, nullptr, nullptr);
            swbench::record("adapter.txt", adapter);
            swbench::record("display.bin", std::string_view(reinterpret_cast<const char*>(&displayInfo), sizeof(displayInfo)));
            swbench::record("wrapped-vs.hlsl", swnative::vertexSource);
            // A graph records its own per-pass sources; only the single-pass path has a wrapped
            // pixel source here, and writing an empty one would conflict with it.
            if (!wrappedPixel.empty()) swbench::record("wrapped-4.hlsl", wrappedPixel);
            swbench::record("vertex.bin", vertex);
            // A graph has no single pixel program: its passes are recorded individually by the
            // graph recorder, so an empty fallback here would conflict with pass-4.bin.
            if (!pixel.empty()) swbench::record("pass-4.bin", pixel);
        }
        if (shared->poisoned) throw std::runtime_error("D3D12 adapter queue invalidated");
        const auto start = Clock::now();
        if (offscreen && unread) throw std::runtime_error("Offscreen result not consumed");
        const UINT index = frame_index();
        auto& frame = *frames[index];
        auto* list = frame.list.Get();
        auto* back = offscreen ? offscreen->texture.Get() : chain->buffers[index].Get();
        const bool bake = lut && !lut->baked;
        const bool timed = timing && timing->valid && phase >= 0;
        const bool queryAvailable = !timed || timing->available(index);
        const bool graphCandidate = graph && graph_replay_eligible(graphReplayEnabled, graph->replay_initialized(), bake, queryAvailable);
        const bool cacheable = graphCandidate || (replayEnabled && !graph && pipeline && !bake && queryAvailable);
        const ReplayKey key{pipeline.get(), lut.get(), timed ? timing.get() : nullptr, back,
            graph.get(), graph ? graph->replay_parity() : 0u};
        auto& cache = recorded[index];
        const bool reuse = cacheable && cache.policy.matches(key);
        uint64_t recordStart = 0;
        int slot = reuse && timed ? static_cast<int>(index) : -1;
        if (reuse) {
            // Check before writing the mapped upload memory, not just at submit.
            if (!frame.executable || !replay_ready(gpu.completed(), frame.last, frame.recording, frame.dead))
                throw std::runtime_error("D3D12 replay submitted without a free slot");
            if (graph) {
                const swgraph::Frame input{data.w, data.h, data.z, data.t, data.dt, data.frame, {0, 0}};
                graph->refresh_replay(index, input, displayInfo, values, cursor);
                if (timed) timing->resume_fixed(index, graph->replay_pass_mask());
            } else {
                update_native_constants(index, data);
            }
        } else {
            const auto beginStart = Profile::now();
            if (!frame.begin(gpu)) throw std::runtime_error("D3D12 frame submitted without a free slot");
            recordStart = Profile::now();
            if (profile.on) profile.beginUs += double(recordStart - beginStart) / 1000.;
            cache = {}; // The old list has now been reset, so its owners can go.
            collect_completed();
            if (cacheable) {
                // Retain before recording/ExecuteCommandLists, even on failure.
                cache.pipeline = pipeline;
                cache.graph = graph;
                cache.lut = lut;
                if (timed) cache.timing = timing;
            } else {
                leases.hold(index, {pipeline, lut, baker, graph, timing});
            }
            const auto view = offscreen ? offscreen->view() : chain->view(index);
            const auto resting = offscreen ? offscreen->resting_state() : D3D12_RESOURCE_STATE_PRESENT;
            if (!graph) update_native_constants(index, data);
            if (bake) baker->record(list, *lut);
            transition(list, back, resting, D3D12_RESOURCE_STATE_RENDER_TARGET);
            if (graph) graph->initialize(list);
            if (graph && timed) slot = cacheable ? timing->start_fixed(list, index) : timing->start(list);
            if (graph) {
                const swgraph::Frame input{data.w, data.h, data.z, data.t, data.dt, data.frame, {0, 0}};
                graph->record(list, index, input, view, displayInfo, values, cursor, lut.get(), timing.get(), slot);
            } else {
                if (lut && !bake) lut->bind_heap(list);
                list->SetGraphicsRootSignature(nativeRoot);
                list->SetPipelineState(pipeline->Get());
                if (lut) list->SetGraphicsRootDescriptorTable(nativeLayout.count, lut->gpu_handle(0));
                const auto base = upload->GetGPUVirtualAddress();
                for (UINT i = 0; i < nativeLayout.count; ++i)
                    list->SetGraphicsRootConstantBufferView(i, base + NativeLayout::offset(index, static_cast<NativeLayout::Block>(nativeLayout.blocks[i])));
                const D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
                const D3D12_RECT rect{0, 0, LONG(w), LONG(h)};
                list->RSSetViewports(1, &vp);
                list->RSSetScissorRects(1, &rect);
                list->OMSetRenderTargets(1, &view, FALSE, nullptr);
                list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                // Match the D3D11 single-pass draw interval, not state recording.
                if (timed) slot = cacheable ? timing->start_fixed(list, index) : timing->start(list);
                list->DrawInstanced(3, 1, 0, 0);
            }
            if (timing) timing->end(list, slot);
            transition(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, resting);
            if (offscreen && !offscreen->sampleOnly) offscreen->copy(list);
        }
        submittedWork = true;
        try {
            if (profile.on) {
                if (reuse) {
                    ++profile.hits;
                } else {
                    ++profile.records;
                    profile.recordUs += double(Profile::now() - recordStart) / 1000.;
                }
            }
            last = reuse ? frame.replay(gpu, &profile) : frame.submit(gpu, &profile);
        } catch (...) {
            shared->poisoned = true;
            throw;
        }
        if (cacheable) {
            if (reuse) {
                if (graph)
                    ++graphReplayHits;
                else
                    ++replayHits;
            } else {
                cache.policy.recorded(key);
                if (graph)
                    ++graphReplayRecords;
                else
                    ++replayRecords;
            }
        } else {
            leases.submitted(index, last);
            if (graph && graphReplayEnabled)
                ++graphReplayFallbacks;
            else if (replayEnabled)
                ++replayFallbacks;
        }
        if (graph) graph->submitted(last);
        if (bake) {
            lut->baked = true;
            ++lutBakes;
        }
        if (timing) timing->submitted(slot, last, data.frame, phase);
        const auto before = Clock::now();
        if (offscreen) {
            unread = !offscreen->sampleOnly;
            cadence.presented_ok();
        } else {
            const auto result = chain->swap->Present(1, 0);
            check(result, "D3D12 Present");
            if (result == S_OK) cadence.presented_ok();
        }
        if (submit) *submit = std::chrono::duration<double, std::milli>(before - start).count();
        if (present) *present = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
    }
};
}

#pragma once
#include "shader_compiler.h"
#include "console_output.h"
#include "utf8_path.h"
#include "benchmark_identity.h"
#include <print>
#include "static_reflection.h"
#include "native_inputs.h"
#include "animation_clock.h"
#include "wallpaper_exposure.h"
// Shared renderer.
// The single compilation entry point for the renderer. Diagnostics are printed
// before the failure so the session log keeps the compiler's own message.
static ComPtr<ID3DBlob> compile(const std::string& src, const char* target) {
    ComPtr<ID3DBlob> blob, errors;
    const HRESULT hr = swcompile::compile_raw(src.data(), src.size(), target, blob, errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()) << '\n';
    check(hr, "shader compile");
    return blob;
}
struct alignas(16) Constants {
    float w, h, z, t, dt;
    uint32_t frame;
    float pad[2];
};
static_assert(sizeof(Constants) == 32 && offsetof(Constants, t) == 12 && offsetof(Constants, dt) == 16 && offsetof(Constants, frame) == 20);
// A multi-output controller creates one hardware device and immediate context per DXGI adapter.
// Access is serialized on its message-pump thread; feedback and swapchains remain per output.
struct SharedGpu {
    swgraph::ImmutableGpu immutable;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    explicit SharedGpu(IDXGIAdapter1* a) {
        check(D3D11CreateDevice(a, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "output adapter device");
        auto code = compile(swnative::vertexSource, "vs_5_0");
        check(dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs), "shared vertex shader");
    }
};
struct Renderer {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> cb, dateBuffer, displayBuffer, animationBuffer;
    // Per-instance animation state, advanced in draw(): the integrated phase for
    // iAnimTime and the independent wall clock for iAnimElapsed. Both stay zero
    // and unbound for a shader that did not opt in.
    swanim::Clock animationClock;
    swanim::SmoothedCursor smoothedCursor;
    swanim::OptIn animationOptIn{};
    // Set when the artwork opted into smoothed cursor input, so the host can
    // ease toward the pointer instead of snapping.
    swparam::Cursor latestCursor{};
    swparam::NativeInputs inputs;
    swcolor::DisplayInfo displayInfo = swcolor::shader_info(swcolor::describe({}));
    bool displayBound = false, lutBound = false, exposureBound = false;
    double exposureEV = 0;
    unsigned lutSlot = 0;
    swcolor::DisplayLut colorLut;
    ComPtr<ID3D11RenderTargetView> rt;
    HANDLE ready = nullptr;
    UINT w, h;
    DXGI_ADAPTER_DESC desc{};
    std::string vertexBytes, pixelBytes, wrappedPixel;
    // Per-phase identity scopes can outlive a renderer, so track which scope was written.
    const std::filesystem::path* identityScope = nullptr;
    ComPtr<IDXGIAdapter3> memoryAdapter;
    std::unique_ptr<GpuTiming> timing;
    std::unique_ptr<swgraph::Graph> graph;
    bool instrumented = false;
    bool adaptive = false;
    using SurfaceFormat = swcolor::SurfaceFormat;
    SurfaceFormat surface = SurfaceFormat::SDR8, requestedSurface = SurfaceFormat::SDR8;
    std::shared_ptr<SharedGpu> shared;
    swstatic::Latch cadence;
    std::shared_ptr<ComPtr<ID3D11PixelShader>> shaderLease;
    bool stageOnly = false;
    struct CompositionLost : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    struct SurfaceCandidate {
        ComPtr<IDXGISwapChain1> swap;
        ComPtr<ID3D11RenderTargetView> rt;
        HANDLE ready = nullptr;
        SurfaceCandidate() = default;
        SurfaceCandidate(const SurfaceCandidate&) = delete;
        SurfaceCandidate& operator=(const SurfaceCandidate&) = delete;
        ~SurfaceCandidate() {
            if (ready) CloseHandle(ready);
        }
    };
    SurfaceFormat prepare_surface(SurfaceCandidate& out, IDXGIFactory2* factory, UINT width, UINT height, SurfaceFormat format) {
        const bool tryPQ = format == SurfaceFormat::PQ10;
        DXGI_SWAP_CHAIN_DESC1 sc{};
        sc.Width = width;
        sc.Height = height;
        sc.Format = swcolor::fp16_surface(format) ? swhdr::format : swcolor::packed_surface(format) ? swhdr::pqFormat
                                                                                                    : DXGI_FORMAT_B8G8R8A8_UNORM;
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.Scaling = DXGI_SCALING_STRETCH;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sc.AlphaMode = swcolor::packed_surface(format) ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED;
        sc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        const HRESULT create = factory->CreateSwapChainForComposition(dev.Get(), &sc, nullptr, &out.swap);
        if (tryPQ) {
            if (FAILED(create) && !swhdr::unsupported_pq(create)) check(create, "PQ composition swapchain");
            if (FAILED(create) || !swhdr::configure_pq(out.swap.Get())) {
                out.swap.Reset();
                std::cerr << "Packed PQ HDR unsupported; using FP16 scRGB\n";
                return prepare_surface(out, factory, width, height, SurfaceFormat::ScRGB16);
            }
        } else {
            check(create, "Composition swapchain");
            if (swcolor::fp16_surface(format)) swhdr::configure(out.swap.Get());
        }
        if (format == SurfaceFormat::SDR10) {
            ComPtr<IDXGISwapChain3> chain;
            check(out.swap.As(&chain), "10-bit SDR swapchain interface");
            constexpr auto space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
            UINT support = 0;
            check(chain->CheckColorSpaceSupport(space, &support), "10-bit SDR colour-space support");
            if (!(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) throw std::runtime_error("10-bit SDR presentation unsupported; disable 10-bit SDR");
            check(chain->SetColorSpace1(space), "10-bit SDR colour space");
        }
        ComPtr<IDXGISwapChain2> s2;
        check(out.swap.As(&s2), "Composition swapchain2");
        check(s2->SetMaximumFrameLatency(1), "Composition frame latency");
        ComPtr<ID3D11Texture2D> back;
        check(out.swap->GetBuffer(0, IID_PPV_ARGS(&back)), "Composition backbuffer");
        check(dev->CreateRenderTargetView(back.Get(), nullptr, &out.rt), "Composition RTV");
        out.ready = s2->GetFrameLatencyWaitableObject();
        if (!out.ready) throw std::runtime_error("No DXGI frame latency handle");
        return format;
    }
    static D2D_MATRIX_3X2_F transform(UINT width, UINT height, UINT outputW, UINT outputH) {
        D2D_MATRIX_3X2_F m{};
        m._11 = float(outputW) / width;
        m._22 = float(outputH) / height;
        return m;
    }
    void reconfigure(UINT width, UINT height, UINT outputW, UINT outputH, SurfaceFormat format, const shader_source::Loaded* replacement, const swparam::Overrides* values = nullptr) {
        if (!swap || !visual || !comp || !width || !height) throw std::runtime_error("Invalid live output reconfiguration");
        if (graph && (width != w || height != h) && !replacement) throw std::runtime_error("Replacement shader required for graph resize");
        std::vector<swparam::Slot> packed;
        if (values && !replacement) packed = swparam::pack_overrides(inputs.schema, *values);
        std::unique_ptr<Renderer> staged;
        if (replacement) {
            staged = std::make_unique<Renderer>(dev.Get(), ctx.Get(), width, height, swcolor::hdr_surface(format), true, shared);
            staged->load_prepared(*replacement, values ? *values : swparam::Overrides{});
        }
        std::unique_ptr<GpuTiming> newTiming;
        if (adaptive || instrumented) {
            auto* g = staged ? staged->graph.get() : graph.get();
            newTiming = std::make_unique<GpuTiming>(dev.Get(), instrumented && g ? g->ids : std::array<bool, 5>{});
        }
        SurfaceCandidate next;
        ComPtr<IDXGIDevice> dx;
        check(dev.As(&dx), "Resize DXGI device");
        ComPtr<IDXGIAdapter> adapter;
        check(dx->GetAdapter(&adapter), "Resize adapter");
        ComPtr<IDXGIFactory2> factory;
        check(adapter->GetParent(IID_PPV_ARGS(&factory)), "Resize factory");
        const auto actual = prepare_surface(next, factory.Get(), width, height, swcolor::surface_attempt(requestedSurface, surface, format));
        // Both visual properties are submitted in one DirectComposition transaction.
        try {
            check(visual->SetContent(next.swap.Get()), "Replacement visual content");
            check(visual->SetTransform(transform(width, height, outputW, outputH)), "Replacement transform");
            check(comp->Commit(), "Replacement composition commit");
        } catch (...) {
            auto content = visual->SetContent(swap.Get());
            auto matrix = visual->SetTransform(transform(w, h, outputW, outputH));
            auto commit = comp->Commit();
            if (FAILED(content) || FAILED(matrix) || FAILED(commit)) throw CompositionLost("Cannot restore composition after failed reconfiguration");
            throw;
        }
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        swap.Swap(next.swap);
        rt.Swap(next.rt);
        std::swap(ready, next.ready);
        w = width;
        h = height;
        requestedSurface = format;
        surface = actual;
        // A resize can also lose PQ support. Match the actual transport before the next draw.
        const auto encoding = swcolor::surface_encoding(surface);
        if (bool(displayInfo.hdr) == swcolor::hdr_surface(surface) && displayInfo.encoding != encoding) {
            displayInfo.encoding = encoding;
            if (displayBuffer) ctx->UpdateSubresource(displayBuffer.Get(), 0, nullptr, &displayInfo, 0, 0);
        }
        if (staged) {
            release_shader_bindings();
            ps.Swap(staged->ps);
            dateBuffer.Swap(staged->dateBuffer);
            animationBuffer.Swap(staged->animationBuffer);
            animationOptIn = staged->animationOptIn;
            animationClock = staged->animationClock;
            smoothedCursor = staged->smoothedCursor;
            std::swap(inputs, staged->inputs);
            displayBound = staged->displayBound;
            exposureBound = staged->exposureBound;
            lutBound = staged->lutBound;
            lutSlot = staged->lutSlot;
            if (!lutBound) colorLut.reset();
            graph.swap(staged->graph);
            shaderLease.swap(staged->shaderLease);
            cadence = staged->cadence;
            sync_exposure();
        }
        if (values && !replacement) inputs.apply_packed(ctx.Get(), std::move(packed));
        cadence.loaded(cadence.renderOnce);
        timing = std::move(newTiming);
    }
    void set_display(const swcolor::DisplayDescription& description) {
        auto next = swcolor::shader_info(description);
        next.padding[1] = displayInfo.padding[1];
        if (swap) next.encoding = swcolor::surface_encoding(surface);
        if (swcolor::same_info(displayInfo, next)) return;
        displayInfo = next;
        if (swbench::active) {
            record_identity();
            swbench::record("wrapped-vs.hlsl", swnative::vertexSource);
        }
        if (displayBuffer) ctx->UpdateSubresource(displayBuffer.Get(), 0, nullptr, &displayInfo, 0, 0);
        cadence.presented = false;
    }
    // A presentation-only change keeps the pixel shader and graph feedback.
    // The caller must discard any reservation on the old frame-latency handle.
    bool presentation_changed(const swcolor::Presentation& target) const {
        return target.format() != requestedSurface;
    }
    bool apply_presentation(const swcolor::Presentation& target, UINT outputW, UINT outputH) {
        const bool changed = presentation_changed(target);
        if (changed)
            reconfigure(w, h, outputW, outputH, target.format(), nullptr);
        set_display(target.display);
        return changed;
    }
    bool sync_exposure() {
        const bool supported = graph ? graph->usesExposure : exposureBound;
        if ((graph || ps) && !supported && exposureEV != 0)
            std::cerr << "Wallpaper exposure unavailable: recompile or reimport this legacy shader.\n";
        const auto bits = supported ? swexposure::gain_delta_bits(exposureEV) : 0u;
        if (displayInfo.padding[1] == bits) return false;
        displayInfo.padding[1] = bits;
        if (displayBuffer) ctx->UpdateSubresource(displayBuffer.Get(), 0, nullptr, &displayInfo, 0, 0);
        cadence.presented = false;
        return true;
    }
    bool set_exposure(double ev) {
        if (!swexposure::valid(ev)) throw std::runtime_error("Wallpaper exposure must be -4..2 EV");
        if (ev == exposureEV) return false;
        exposureEV = ev;
        return sync_exposure();
    }
    void create_display_buffer() {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(swcolor::DisplayInfo);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = &displayInfo;
        check(dev->CreateBuffer(&bd, &init, &displayBuffer), "display constants");
    }
    bool needs_frame(bool continuous = false) const noexcept { return cadence.needs_frame(continuous); }
    // The drift rate the integrated clock accumulates. It is an ordinary declared
    // parameter, so it keeps its own range, preset and profile behaviour; the
    // host only reads it to advance the phase.
    double animation_rate() const {
        if (!animationOptIn.integratedTime) return 1;
        for (size_t i = 0; i < inputs.schema.parameters.size() && i < inputs.values.size(); ++i) {
            if (inputs.schema.parameters[i].key != swanim::rateKey) continue;
            uint32_t bits = inputs.values[i].words[0];
            float value;
            std::memcpy(&value, &bits, sizeof value);
            return swanim::Clock::usable(value) ? double(value) : 0;
        }
        return 1;
    }
    void classify(bool isStatic) {
        if (adaptive && !isStatic && (!timing || !timing->valid)) std::cerr << "Adaptive GPU budget unavailable; configured FPS retained\n";
        cadence.loaded(isStatic);
        std::cout << (isStatic ? "Shader cadence: static (render once)\n" : "Shader cadence: continuous\n");
    }
    double vram() const {
        DXGI_QUERY_VIDEO_MEMORY_INFO i{};
        return memoryAdapter && SUCCEEDED(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &i)) ? double(i.CurrentUsage) / 1048576. : na();
    }
    Renderer(HWND hwnd, UINT width, UINT height, UINT outputW, UINT outputH, bool instrument = false, SurfaceFormat format = SurfaceFormat::SDR8, std::shared_ptr<SharedGpu> gpu = {}, bool adaptiveMode = false) : w(width), h(height), instrumented(instrument), adaptive(adaptiveMode), requestedSurface(format), shared(std::move(gpu)) {
        if (shared) {
            dev = shared->dev;
            ctx = shared->ctx;
        } else
            check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "D3D11CreateDevice");
        ComPtr<IDXGIDevice> dx;
        check(dev.As(&dx), "IDXGIDevice");
        ComPtr<IDXGIAdapter> adapter;
        check(dx->GetAdapter(&adapter), "adapter");
        check(adapter->GetDesc(&desc), "adapter description");
        if (instrument) adapter.As(&memoryAdapter);
        std::print("Adapter: {}\n", swcon::narrow(desc.Description));
        ComPtr<IDXGIFactory2> factory;
        check(adapter->GetParent(IID_PPV_ARGS(&factory)), "DXGI factory");
        SurfaceCandidate initial;
        surface = prepare_surface(initial, factory.Get(), w, h, requestedSurface);
        if (surface == SurfaceFormat::PQ10)
            std::cout << "Output: packed 10-bit PQ Rec.2020 HDR\n";
        else if (surface == SurfaceFormat::ScRGB16)
            std::cout << "Output: FP16 linear scRGB (1.0 white = 80 nits)\n";
        else if (surface == SurfaceFormat::LinearSDR16)
            std::cout << "Output: FP16 linear SDR/WCG (1.0 = relative white)\n";
        else if (surface == SurfaceFormat::SDR10)
            std::cout << "Output: packed 10-bit SDR Rec.709\n";
        check(DCompositionCreateDevice(dx.Get(), IID_PPV_ARGS(&comp)), "DirectComposition");
        check(comp->CreateTargetForHwnd(hwnd, TRUE, &target), "composition target");
        check(comp->CreateVisual(&visual), "visual");
        check(visual->SetContent(initial.swap.Get()), "visual content");
        check(visual->SetTransform(transform(w, h, outputW, outputH)), "visual scale");
        check(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR), "visual interpolation");
        if (shared)
            vs = shared->vs;
        else {
            auto code = compile(swnative::vertexSource, "vs_5_0");
            swbench::vertex(code->GetBufferPointer(), code->GetBufferSize());
            vertexBytes.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
            if (swbench::active) swbench::record("wrapped-vs.hlsl", swnative::vertexSource);
            check(dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs), "vertex shader");
        }
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(Constants);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check(dev->CreateBuffer(&bd, nullptr, &cb), "constant buffer");
        create_display_buffer();
        if (instrument || adaptive) {
            timing = std::make_unique<GpuTiming>(dev.Get());
            if (!timing->valid) std::cerr << "GPU timestamp queries unavailable\n";
        }
        // Publish only after all potentially failing resource preparation is complete.
        check(target->SetRoot(visual.Get()), "root visual");
        check(comp->Commit(), "composition commit");
        swap.Swap(initial.swap);
        rt.Swap(initial.rt);
        std::swap(ready, initial.ready);
    }
    // Application-owned off-screen target, no swapchain or desktop attachment.
    Renderer(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height, bool hdrMode, bool shaderStage = false, std::shared_ptr<SharedGpu> gpu = {}) : w(width), h(height), surface(hdrMode ? SurfaceFormat::ScRGB16 : SurfaceFormat::SDR8), requestedSurface(surface), shared(std::move(gpu)), stageOnly(shaderStage) {
        dev = device;
        ctx = context;
        if (stageOnly) return;
        displayInfo = swcolor::shader_info(swcolor::preview_display());
        if (shared)
            vs = shared->vs;
        else {
            auto code = compile(swnative::vertexSource, "vs_5_0");
            check(dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs), "preview vertex shader");
        }
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(Constants);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check(dev->CreateBuffer(&bd, nullptr, &cb), "preview constants");
        create_display_buffer();
        D3D11_TEXTURE2D_DESC td{};
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = hdrMode ? swhdr::format : DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;
        check(dev->CreateTexture2D(&td, nullptr, &texture), "preview texture");
        check(dev->CreateRenderTargetView(texture.Get(), nullptr, &rt), "preview target");
    }
    ~Renderer() {
        if (ctx && !stageOnly) {
            ctx->ClearState();
            ctx->Flush();
        }
        if (target) {
            target->SetRoot(nullptr);
            comp->Commit();
        }
        if (ready) CloseHandle(ready);
        if (shared) {
            graph.reset();
            colorLut.reset();
            shaderLease.reset();
            shared->immutable.prune();
        }
    }
    // The immediate context retains references to the last native shader and
    // date buffer. Clear them only after preparation has succeeded; staging
    // must not disturb the currently published renderer.
    void release_shader_bindings() {
        if (stageOnly || !ps) return;
        ctx->PSSetShader(nullptr, nullptr, 0);
        ID3D11Buffer* empty = nullptr;
        ctx->PSSetConstantBuffers(1, 1, &empty);
        ctx->PSSetConstantBuffers(5, 1, &empty);
        inputs.unbind(ctx.Get());
    }
    bool set_parameters(const swparam::Overrides& values) {
        if (!inputs.set_parameters(ctx.Get(), values)) return false;
        cadence.presented = false;
        return true;
    }
    bool uses_cursor() const noexcept { return bool(inputs.cursorBuffer); }
    void set_cursor(swparam::Cursor value) {
        if (value.x >= static_cast<float>(w) || value.y >= static_cast<float>(h)) value = {};
        // A shader that asked for smoothing receives the eased position at draw
        // time rather than this sample, so the approach is time-based and the
        // release eases back through the same rule.
        if (animationOptIn.smoothedCursor) {
            latestCursor = value;
            cadence.presented = false;
            return;
        }
        if (graph)
            graph->set_cursor(value);
        else
            inputs.set_cursor(ctx.Get(), value);
    }
    void load_text(const std::string& source, const swparam::Overrides& values = {}, std::string_view prepared = {}, const swparam::Schema* schema = nullptr) {
        swgraph::ImmutableGpu::PruneOnExit prune{shared ? &shared->immutable : nullptr};
        auto metadata = swcolor::authored_metadata(source);
        // A translated wallpaper carries no parameter declarations, so its
        // schema comes from the sidecar kept beside it.
        if (schema) metadata.schema = *schema;
        auto packed = swparam::pack_overrides(metadata.schema, values);
        ComPtr<ID3DBlob> code;
        if (prepared.empty()) {
            const auto wrapped = swnative::wrap(source, metadata);
            wrappedPixel = wrapped;
            swbench::record("wrapped-4.hlsl", wrapped);
            code = compile(wrapped, "ps_5_0");
            prepared = std::string_view(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
        }
        pixelBytes.assign(prepared.data(), prepared.size());
        auto bindings = shader_source::inspect_bindings(std::string(prepared), &metadata.schema);
        swparam::NativeInputs nextInputs(dev.Get(), std::move(metadata.schema), bindings.parameters, bindings.cursor);
        nextInputs.apply_packed(ctx.Get(), std::move(packed));
        ComPtr<ID3D11PixelShader> candidate;
        std::shared_ptr<ComPtr<ID3D11PixelShader>> lease;
        if (shared) {
            swbench::pixel(prepared);
            lease = shared->immutable.pixel(dev.Get(), prepared.data(), prepared.size());
            candidate = *lease;
        } else
            check(dev->CreatePixelShader(prepared.data(), prepared.size(), nullptr, &candidate), "pixel shader");
        if ((graph && instrumented) || (adaptive && !instrumented)) timing = std::make_unique<GpuTiming>(dev.Get());
        release_shader_bindings();
        graph.reset();
        ps = candidate;
        shaderLease = std::move(lease);
        dateBuffer.Reset();
        inputs = std::move(nextInputs);
        displayBound = bindings.display;
        exposureBound = bindings.exposure;
        lutBound = bindings.lut;
        lutSlot = bindings.lutSlot;
        animationOptIn = metadata.animation;
        animationBuffer.Reset();
        animationClock = {};
        smoothedCursor.reset();
        if (!lutBound) colorLut.reset();
        sync_exposure();
        if (bindings.animation) {
            D3D11_BUFFER_DESC abd{};
            abd.ByteWidth = 16;
            abd.Usage = D3D11_USAGE_DEFAULT;
            abd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            check(dev->CreateBuffer(&abd, nullptr, &animationBuffer), "animation constants");
        }
        // A shader that animates through host timing is never static, even when
        // its own reflected inputs look immutable: the host advances its phase.
        const bool hostAnimated = bindings.animation && swanim::declares_time(animationOptIn);
        classify(!hostAnimated && swstatic::is_static(prepared.data(), prepared.size(), false, bindings.parameters));
    }
    void load_prepared(const shader_source::Loaded& shader, const swparam::Overrides& values = {}) {
        if (shader.type == shader_source::Kind::Hlsl) {
            if (shader.prewrapped) {
                // The wrapper is already in the source, so it is compiled as-is.
                auto code = compile(shader.source, "ps_5_0");
                load_text(shader.source, values, std::string_view(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()), &shader.schema);
                return;
            }
            load_text(shader.source, values);
            return;
        }
        swgraph::ImmutableGpu::PruneOnExit prune{shared ? &shared->immutable : nullptr};
        if (shader.type == shader_source::Kind::Package || (shader.type == shader_source::Kind::Graph && shader.hasGraph)) {
            // A native graph source arrives already compiled into the same
            // package shape, so both kinds share one executor path.
            const swp::Package parsed = shader.type == shader_source::Kind::Package ? swp::parse(shader.source) : shader.graphPackage;
            swbench::graph(parsed);
            pixelBytes.clear();
            if (shader.type == shader_source::Kind::Graph) {
                try {
                    swbench::graph_source(swg::parse_source(shader.source));
                } catch (const std::exception&) {
                }
            }
            auto packed = swparam::pack_overrides(parsed.schema, values);
            auto candidate = std::make_unique<swgraph::Graph>(dev.Get(), ctx.Get(), w, h, parsed, shared ? &shared->immutable : nullptr);
            swparam::NativeInputs nextInputs(dev.Get(), parsed.schema, candidate->usesParameters, candidate->usesCursor);
            nextInputs.apply_packed(ctx.Get(), std::move(packed));
            std::unique_ptr<GpuTiming> newTiming;
            if (instrumented || adaptive) {
                newTiming = std::make_unique<GpuTiming>(dev.Get(), instrumented ? candidate->ids : std::array<bool, 5>{});
                if (!newTiming->valid) std::cerr << "Graph GPU timing unavailable\n";
            }
            bool isStatic = swstatic::package_static(parsed, candidate->usesParameters);
            release_shader_bindings();
            graph = std::move(candidate);
            if (instrumented || adaptive) timing = std::move(newTiming);
            ps.Reset();
            shaderLease.reset();
            dateBuffer.Reset();
            inputs = std::move(nextInputs);
            displayBound = false;
            exposureBound = false;
            lutBound = false;
            lutSlot = 0;
            colorLut.reset();
            // A graph carries no host animation block, so retire any state the
            // previous single-pass shader left behind.
            animationOptIn = {};
            animationBuffer.Reset();
            animationClock = {};
            smoothedCursor.reset();
            sync_exposure();
            classify(isStatic);
            return;
        }
        if (!values.empty()) throw std::runtime_error("Shader parameters require HLSL or a metadata-bearing SWP8 package");
        const auto& bytecode = shader.compiled_bytes();
        auto bindings = shader_source::inspect_bindings(bytecode);
        ComPtr<ID3D11PixelShader> candidate;
        ComPtr<ID3D11Buffer> extra;
        std::shared_ptr<ComPtr<ID3D11PixelShader>> lease;
        if (shared) {
            swbench::pixel(bytecode);
            lease = shared->immutable.pixel(dev.Get(), bytecode.data(), bytecode.size());
            candidate = *lease;
        } else
            check(dev->CreatePixelShader(bytecode.data(), bytecode.size(), nullptr, &candidate), "compiled pixel shader");
        if (bindings.date) {
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = 16;
            bd.Usage = D3D11_USAGE_DEFAULT;
            bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            check(dev->CreateBuffer(&bd, nullptr, &extra), "date constant buffer");
        }
        if ((graph && instrumented) || (adaptive && !instrumented)) timing = std::make_unique<GpuTiming>(dev.Get());
        release_shader_bindings();
        graph.reset();
        ps = candidate;
        shaderLease = std::move(lease);
        dateBuffer = extra;
        inputs = {};
        displayBound = bindings.display;
        exposureBound = bindings.exposure;
        lutBound = bindings.lut;
        lutSlot = bindings.lutSlot;
        // Raw bytecode has no authored metadata, so it never carries host timing.
        animationOptIn = {};
        animationBuffer.Reset();
        animationClock = {};
        smoothedCursor.reset();
        if (!lutBound) colorLut.reset();
        sync_exposure();
        classify(swstatic::is_static(bytecode.data(), bytecode.size()));
    }
    void load(const fs::path& path, const swparam::Overrides& values = {}) { load_prepared(shader_source::prepare(path, stopEvent, swshader::Toolchain::Fxc), values); }
    void render(const Constants& data, int phase = -1) {
        if (graph) {
            auto* slot = timing && phase >= 0 ? timing->start(ctx.Get(), data.frame, phase) : nullptr;
            swgraph::Frame frameData{data.w, data.h, data.z, data.t, data.dt, data.frame, {0, 0}};
            graph->draw(frameData, vs.Get(), rt.Get(), timing.get(), slot, displayInfo, &inputs);
            if (slot) timing->end(ctx.Get(), slot);
        } else {
            ctx->UpdateSubresource(cb.Get(), 0, nullptr, &data, 0, 0);
            ID3D11Buffer* b = cb.Get();
            ctx->PSSetConstantBuffers(0, 1, &b);
            ID3D11Buffer* display = displayBound ? displayBuffer.Get() : nullptr;
            ctx->PSSetConstantBuffers(7, 1, &display);
            if (shared && !dateBuffer) {
                ID3D11Buffer* empty = nullptr;
                ctx->PSSetConstantBuffers(1, 1, &empty);
            }
            if (dateBuffer) {
                SYSTEMTIME t{};
                GetLocalTime(&t);
                float date[4]{float(t.wYear), float(t.wMonth - 1), float(t.wDay), float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) * .001f};
                ctx->UpdateSubresource(dateBuffer.Get(), 0, nullptr, date, 0, 0);
                ID3D11Buffer* extra = dateBuffer.Get();
                ctx->PSSetConstantBuffers(1, 1, &extra);
            }
            if (animationBuffer) {
                // The integrated phase advances by rate * dt, so editing the rate
                // changes only what happens next. iTime keeps its baseline meaning
                // and the artwork reads iAnimTime instead.
                const double rate = animation_rate();
                animationClock.advance(data.dt, rate);
                float animation[4]{float(animationClock.time()), float(animationClock.wall()), 0, 0};
                ctx->UpdateSubresource(animationBuffer.Get(), 0, nullptr, animation, 0, 0);
                ID3D11Buffer* extra = animationBuffer.Get();
                ctx->PSSetConstantBuffers(5, 1, &extra);
            }
            if (animationOptIn.smoothedCursor) {
                // Feed the eased position, not the raw sample. An invalid sample
                // means the pointer left the surface, so it eases to centre.
                smoothedCursor.advance(latestCursor.x, latestCursor.y, data.dt, latestCursor.valid == 1);
                swparam::Cursor eased{float(smoothedCursor.x), float(smoothedCursor.y), latestCursor.buttons ? 1u : 0u, latestCursor.buttons};
                // The artwork still needs to know whether the pointer is present;
                // the smoothed position is meaningless without a valid sample.
                if (latestCursor.valid != 1) eased.valid = 0;
                inputs.set_cursor(ctx.Get(), eased);
            }
            D3D11_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
            ctx->RSSetViewports(1, &vp);
            ID3D11RenderTargetView* view = rt.Get();
            ctx->OMSetRenderTargets(1, &view, nullptr);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(vs.Get(), nullptr, 0);
            if (lutBound) colorLut.bind(dev.Get(), ctx.Get(), displayInfo, lutSlot, shared ? &shared->immutable.luts : nullptr);
            inputs.bind(ctx.Get());
            ctx->PSSetShader(ps.Get(), nullptr, 0);
            auto* slot = timing && phase >= 0 ? timing->start(ctx.Get(), data.frame, phase) : nullptr;
            ctx->Draw(3, 0);
            if (slot) timing->end(ctx.Get(), slot);
            inputs.unbind(ctx.Get());
            if (lutBound) swcolor::DisplayLut::unbind(ctx.Get());
        }
    }
    // A resident phase never draws, so the identity set is written whenever the phase scope
    // changes rather than only on the first draw.
    void record_identity() {
        if (!swbench::active) return;
        // Rewriting identical bytes is accepted, so calling this before and after a load is safe
        // and avoids recording an empty shader for the phase.
        identityScope = swbench::active;
        char adapter[256]{};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, adapter, sizeof(adapter) - 1, nullptr, nullptr);
        swbench::record("adapter.txt", adapter);
        swbench::record("display.bin", std::string_view(reinterpret_cast<const char*>(&displayInfo), sizeof(displayInfo)));
        swbench::record("vertex.bin", vertexBytes);
        if (!pixelBytes.empty()) swbench::record("pass-4.bin", pixelBytes);
    }
    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {
        record_identity();
        auto start = submit ? Clock::now() : Clock::time_point{};
        render(data, phase);
        auto before = (submit || present) ? Clock::now() : Clock::time_point{};
        auto presented = swap->Present(1, 0);
        check(presented, "Present");
        if (presented == S_OK) cadence.presented_ok();
        if (submit) *submit = std::chrono::duration<double, std::milli>(before - start).count();
        if (present) *present = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
    }
};

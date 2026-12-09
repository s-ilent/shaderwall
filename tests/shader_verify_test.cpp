// Shared offscreen shader smoke workload. Build separately for FXC/D3D11 and
// DXC/D3D12: SW_DXC_EXPERIMENT changes graph compilation at compile time.
// Use production renderers, not a second approximation of the colour ABI.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include "pacing.h"
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
#include "hdr_output.h"
#include "shader_container.h"
#include "verify_shader_cache.h"
#include "verify_readback_batch.h"
#include "verify_shader_sha.h"
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent = nullptr;
static void check(HRESULT hr, const char* msg) {
    if (FAILED(hr)) throw std::runtime_error(msg);
}
#include "renderer.h"
#ifdef SW_VERIFY_D3D12
#ifndef SW_DXC_EXPERIMENT
#error D3D12 verification must use the pinned DXC configuration
#endif
#include "d3d12_single.h"
#endif

namespace {
constexpr UINT W = 64, H = 36;
constexpr unsigned frames = 2;
#ifdef SW_VERIFY_D3D12
constexpr auto backend = "D3D12-DXC";
constexpr auto expectedContainer = swshader::Container::Dxil;
#else
constexpr auto backend = "D3D11-FXC";
constexpr auto expectedContainer = swshader::Container::Dxbc;
#endif
using Stamp = std::chrono::steady_clock;
void elapsed(const char* phase, Stamp::time_point start) {
    std::cout << "TIMING " << backend << ' ' << phase << ' '
              << std::chrono::duration<double, std::milli>(Stamp::now() - start).count() << " ms\n";
}
void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void container(std::string_view bytes) {
    expect(swshader::container(bytes) == expectedContainer, "Wrong shader bytecode container (backend fallback?)");
}
Constants constants(unsigned index) { return {float(W), float(H), 1, float(index) / 60.f, 1.f / 60.f, index, {0, 0}}; }

std::wstring environment(const wchar_t* key) {
    const DWORD n = GetEnvironmentVariableW(key, nullptr, 0);
    if (!n) return {};
    std::wstring value(n, L'\0');
    const DWORD written = GetEnvironmentVariableW(key, value.data(), n);
    if (!written || written >= n) throw std::runtime_error("Verification environment changed");
    value.resize(written);
    return value;
}
fs::path module_path(HMODULE module) {
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) throw std::runtime_error("Cannot identify loaded compiler dependency");
    path.resize(n);
    return fs::path(path);
}
swverify::Cache make_cache() {
    const auto root = environment(L"SHADERWALL_VERIFY_NATIVE_CACHE");
    const auto context = environment(L"SHADERWALL_VERIFY_COMPILER_CONTEXT");
    if (root.empty() || context.empty()) return {{}, {}, swverify::sha256};
    const auto exe = module_path(nullptr);
    const auto directory = exe.parent_path();
    // The executable captures the compile policy, flags and linked wrapper
    // implementation; the exact generated source is also part of each key.
    std::string identity;
    swverify::append_field(identity, swutf8::path(exe));
    swverify::append_field(identity, swverify::sha256_file(exe));
    swverify::append_field(identity, swutf8::path(fs::path(context)));
#ifdef SW_VERIFY_D3D12
    // DXC's runtime enforces executable-relative loading of both pinned DLLs.
    (void)swdxc::runtime();
    for (const auto* name : {L"dxcompiler.dll", L"dxil.dll"}) {
        const auto module = GetModuleHandleW(name);
        if (!module || !fs::equivalent(module_path(module), directory / name)) throw std::runtime_error("DXC identity is not the pinned runtime");
        swverify::append_field(identity, swverify::sha256_file(module_path(module)));
    }
#else
    const auto& api = swcompile::api();
    if (!api.pinned || !fs::equivalent(module_path(api.module), directory / L"d3dcompiler_47.dll")) throw std::runtime_error("FXC identity is not the pinned runtime");
    // Graph compilation uses the linked D3DCompile entry point. It must
    // resolve to the same module as the native wrapper's compiler.
    if (GetModuleHandleW(L"d3dcompiler_47.dll") != api.module) throw std::runtime_error("Graph and native FXC compiler identities differ");
    swverify::append_field(identity, swverify::sha256_file(module_path(api.module)));
#endif
    return {fs::path(root), std::move(identity), swverify::sha256};
}
bool valid_bytecode(std::string_view bytes) {
    if (swshader::container(bytes) != expectedContainer) return false;
#ifdef SW_VERIFY_D3D12
    swdxc::runtime().validate(bytes);
#endif
    return true;
}
std::string native_bytecode(swverify::Cache& cache, const std::string& wrapped) {
#ifdef SW_VERIFY_D3D12
    return cache.get("native|ps_6_0|main|DXC production policy", wrapped, valid_bytecode,
        [&] { return swdxc::runtime().compile(wrapped, "ps_6_0"); });
#else
    return cache.get("native|ps_5_0|main|FXC production policy", wrapped, valid_bytecode,
        [&] { auto code = swcompile::compile(wrapped, "ps_5_0"); return std::string(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()); });
#endif
}
void prepare_graph(shader_source::Loaded& loaded, swverify::Cache& cache) {
    const auto start = Stamp::now();
    // Build the production package and wrap the actual pass sources. Each
    // pass is keyed separately: editing one pass need not recompile others.
    const auto graph = swg::parse_source(loaded.source);
    loaded.graphPackage = swg::build(graph);
    for (auto& pass : loaded.graphPackage.passes) {
        const auto decl = std::find_if(graph.passes.begin(), graph.passes.end(), [&](const swg::PassDecl& d) { return d.id == pass.id; });
        expect(decl != graph.passes.end(), "Graph pass source missing");
        const auto wrapped = swgc::wrap_pass(graph.schema, *decl, graph.hdr);
        const auto label = pass.id == 4 ? std::string("Image") : std::string(1, static_cast<char>('A' + pass.id));
#ifdef SW_VERIFY_D3D12
        const char* policy = "graph|ps_6_0|main_ps|DXC production policy";
        const auto toolchain = swshader::Toolchain::Dxc;
#else
        const char* policy = "graph|ps_5_0|main_ps|FXC strict opt3";
        const auto toolchain = swshader::Toolchain::Fxc;
#endif
        pass.code = cache.get(policy, wrapped, valid_bytecode, [&] { return swgc::compile_pass(wrapped, label, toolchain); });
    }
    loaded.hasGraph = true;
    expect(!loaded.graphPackage.passes.empty(), "Graph has no passes");
    for (const auto& pass : loaded.graphPackage.passes) container(pass.code);
    elapsed("graph-parse-and-compile", start);
}
shader_source::Loaded prepare(const fs::path& path, swverify::Cache& cache) {
    const auto kind = shader_source::kind(path);
    if (kind != shader_source::Kind::Hlsl && kind != shader_source::Kind::Graph)
        throw std::runtime_error("Native .hlsl or .swg input required");
    shader_source::Loaded loaded{kind, shader_source::read(path), {}};
    if (kind == shader_source::Kind::Graph) prepare_graph(loaded, cache);
    return loaded;
}
void pixels(const std::string& bytes, bool fixture, bool native) {
    expect(bytes.size() == W * H * 4u, "Invalid readback byte count");
    unsigned long long sum = 0;
    unsigned minAlpha = 255, maxAlpha = 0;
    for (size_t i = 0; i < bytes.size(); i += 4) {
        const auto r = static_cast<unsigned char>(bytes[i]);
        const auto g = static_cast<unsigned char>(bytes[i + 1]);
        const auto b = static_cast<unsigned char>(bytes[i + 2]);
        const auto a = static_cast<unsigned char>(bytes[i + 3]);
        if (fixture) expect(r == (native ? 255 : 0) && g == (native ? 0 : 255) && b == 0 && a == 255, "Known fixture pixel mismatch");
        minAlpha = std::min(minAlpha, unsigned(a));
        maxAlpha = std::max(maxAlpha, unsigned(a));
        sum += r + g + b;
    }
    if (native) expect(minAlpha == 255 && maxAlpha == 255, "Native presentation did not write opaque alpha");
    // Some legitimate graph outputs are black or have non-opaque alpha. Do
    // not invent an artwork-specific threshold; fixed-output regressions
    // continue to exercise exact pixel values in their original validators.
    std::cout << "READBACK " << backend << " rgb-sum=" << sum << " alpha=" << minAlpha << ':' << maxAlpha << '\n';
}

#ifdef SW_VERIFY_D3D12
struct Harness {
    std::shared_ptr<sw12::AdapterGpu> owner;
    std::vector<std::unique_ptr<sw12::SingleRenderer>> lanes;
    unsigned width = 1;
    bool debug = false, digests = false;
    Harness() {
        const auto mode = environment(L"SHADERWALL_D3D12_VERIFY_BATCH");
        if (!mode.empty()) {
            expect(mode.size() == 1 && mode[0] >= L'1' && mode[0] <= L'4', "Batch width must be 1..4");
            width = unsigned(mode[0] - L'0');
        }
        const auto digestMode = environment(L"SHADERWALL_D3D12_VERIFY_DIGESTS");
        expect(digestMode.empty() || digestMode == L"0" || digestMode == L"1", "Digest mode must be 0 or 1");
        digests = digestMode == L"1";
        const auto debugMode = environment(L"SHADERWALL_D3D12_VERIFY_DEBUG");
        expect(debugMode.empty() || debugMode == L"0" || debugMode == L"1" || debugMode == L"gbv",
            "Debug mode must be 0, 1 or gbv");
        debug = debugMode == L"1" || debugMode == L"gbv";
        const auto start = Stamp::now();
        if (debugMode == L"gbv") {
            ComPtr<ID3D12Debug> layer;
            check(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "D3D12 debug layer unavailable");
            layer->EnableDebugLayer();
            ComPtr<ID3D12Debug1> extended;
            check(layer.As(&extended), "D3D12 GPU-based validation unavailable");
            extended->SetEnableGPUBasedValidation(TRUE);
        }
        owner = std::make_shared<sw12::AdapterGpu>(nullptr, debug, true);
        expect(swdxc::capabilities(owner->device.Get()).sm6(), "D3D12 WARP lacks SM6.0");
        ensure_lanes(1);
        elapsed("device-and-resources", start);
    }
    void ensure_lanes(size_t count) {
        while (lanes.size() < count)
            lanes.push_back(std::make_unique<sw12::SingleRenderer>(nullptr, W, H, W, H, false,
                swcolor::SurfaceFormat::SDR8, owner, false, nullptr, true));
    }
    bool install(size_t lane, const shader_source::Loaded& loaded, swverify::Cache& cache) {
        auto& renderer = *lanes.at(lane);
        expect(!renderer.unread && renderer.slot_ready(), "Replacing an occupied verification lane");
        auto start = Stamp::now();
        const bool native = loaded.type == shader_source::Kind::Hlsl;
        if (native) {
            auto metadata = swcolor::authored_metadata(loaded.source);
            const auto wrapped = swnative::wrap(loaded.source, metadata);
            auto code = native_bytecode(cache, wrapped);
            renderer.wrappedPixel = wrapped;
            elapsed("native-compile-or-cache", start);
            start = Stamp::now();
            renderer.install(std::move(code), std::move(metadata.schema), {}, true);
        } else renderer.load_prepared(loaded);
        if (native) container(renderer.pixel);
        elapsed("pipeline-or-graph-install", start);
        return native;
    }
    uint64_t submit(size_t lane, unsigned frame) {
        auto& renderer = *lanes.at(lane);
        expect(!renderer.unread && renderer.slot_ready(), "D3D12 slot unexpectedly occupied");
        auto start = Stamp::now();
        renderer.draw(constants(frame));
        elapsed("record-and-submit", start);
        return renderer.last;
    }
    void wait(uint64_t fence) {
        const auto start = Stamp::now();
        owner->wait(fence);
        check(owner->removal_reason(), "D3D12 device removed");
        elapsed("fence-wait", start);
    }
    std::string read(size_t lane) {
        const auto start = Stamp::now();
        std::string image;
        expect(lanes.at(lane)->read_preview(image), "D3D12 readback did not complete");
        elapsed("readback", start);
        return image;
    }
    void run(const shader_source::Loaded& loaded, bool fixture, swverify::Cache& cache) {
        const bool native = install(0, loaded, cache);
        for (unsigned frame = 0; frame < (fixture ? 1u : frames); ++frame) {
            wait(submit(0, frame));
            pixels(read(0), fixture, native);
        }
    }
    // Independent lane identity AND temporal identity, including a graph
    // whose second frame depends on its own first frame. Exact 0/1 values
    // survive SDR8 conversion. Run serial and batched in the same process.
    void batch_fixtures(swverify::Cache& cache, unsigned batchWidth) {
        constexpr size_t jobs = 5; // exercises a partial final wave at width 2/3/4
        ensure_lanes(std::min<size_t>(jobs, batchWidth));
        std::array<bool, 4> native{};
        auto counts = swverify::readback_batches(jobs, batchWidth, 2,
            [&](size_t lane, size_t job) {
                const auto r = std::to_string((job + 1) & 1);
                const auto g = std::to_string(((job + 1) >> 1) & 1);
                const auto b = std::to_string(((job + 1) >> 2) & 1);
                const auto color = "float3(" + r + "," + g + "," + b + ")";
                shader_source::Loaded loaded{shader_source::Kind::Hlsl,
                    "void mainImage(out float4 c,float2 p){float3 a=" + color + ";c=float4(iFrame==0?a:1-a,1);}", {}};
                if (job % 2) {
                    loaded.type = shader_source::Kind::Graph;
                    loaded.source = "swg 1\nbuffer A rgba16f size 8 8\npass A\n"
                        "// @shaderwall channel 0 buffer A nearest clamp\n"
                        "void mainImage(out float4 c,float2 p){c=iFrame==0?float4(" + color +
                        ",1):float4(1-swFetch(0,int2(0,0),0).rgb,1);}\nimage\n"
                        "// @shaderwall channel 0 buffer A nearest clamp\n"
                        "void mainImage(out float4 c,float2 p){c=swFetch(0,int2(0,0),0);}\n";
                    prepare_graph(loaded, cache);
                }
                native[lane] = install(lane, loaded, cache);
            },
            [&](size_t lane, size_t, unsigned frame) { return submit(lane, frame); },
            [&](uint64_t fence) { wait(fence); },
            [&](size_t lane, size_t job, unsigned frame) {
                const auto image = read(lane);
                pixels(image, false, native[lane]);
                for (size_t i = 0; i < image.size(); i += 4) {
                    for (unsigned channel = 0; channel < 3; ++channel) {
                        const unsigned bit = unsigned((job + 1) >> channel) & 1;
                        expect(static_cast<unsigned char>(image[i + channel]) == 255u * (bit ^ frame), "Batch fixture lane/frame/feedback mismatch");
                    }
                    expect(static_cast<unsigned char>(image[i + 3]) == 255, "Batch fixture alpha mismatch");
                }
            });
        std::cout << "BATCH FIXTURE width=" << batchWidth << " draws=" << counts.submissions << " waits=" << counts.waits << " reads=" << counts.reads << '\n';
    }
    void finish() {
        // All lane readbacks have been consumed. Teardown may signal the
        // shared queue, so make the final drain/check explicit before PASS.
        const auto start = Stamp::now();
        lanes.clear();
        owner->wait(owner->signal());
        check(owner->removal_reason(), "D3D12 device removed at end of session");
        elapsed("session-teardown", start);
        if (!debug) return;
        ComPtr<ID3D12InfoQueue> queue;
        check(owner->device.As(&queue), "D3D12 debug queue unavailable");
        for (UINT64 i = 0; i < queue->GetNumStoredMessages(); ++i) {
            SIZE_T size = 0;
            check(queue->GetMessage(i, nullptr, &size), "D3D12 debug message size");
            std::vector<std::max_align_t> storage((size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            check(queue->GetMessage(i, message, &size), "D3D12 debug message");
            if (message->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
                throw std::runtime_error(std::string("D3D12 debug: ") + message->pDescription);
        }
        std::cout << "PASS D3D12 debug queue (no warnings/errors)\n";
    }
    void run_paths(const std::vector<fs::path>& paths, swverify::Cache& cache) {
        if (width > 1) {
            batch_fixtures(cache, 1);
            batch_fixtures(cache, width);
        }
        const auto catalogueStart = Stamp::now();
        ensure_lanes(std::min<size_t>(paths.size(), width));
        std::array<bool, 4> native{};
        auto counts = swverify::readback_batches(paths.size(), width, frames,
            [&](size_t lane, size_t job) {
                std::cout << "SHADER " << swutf8::path(paths[job]) << " lane=" << lane << '\n';
                native[lane] = install(lane, prepare(paths[job], cache), cache);
            },
            [&](size_t lane, size_t, unsigned frame) { return submit(lane, frame); },
            [&](uint64_t fence) { wait(fence); },
            [&](size_t lane, size_t job, unsigned frame) {
                std::cout << "SHADER FRAME " << swutf8::path(paths[job]) << " frame=" << frame << " lane=" << lane << '\n';
                const auto image = read(lane);
                pixels(image, false, native[lane]);
                if (digests) std::cout << "FRAME-DIGEST " << std::dec << job << ' ' << frame << ' ' << swverify::sha256(image) << '\n';
            });
        elapsed("catalogue", catalogueStart);
        std::cout << "BATCH CATALOGUE width=" << width << " draws=" << counts.submissions << " waits=" << counts.waits << " reads=" << counts.reads << '\n';
    }
};
#else
struct Harness {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<Renderer> renderer;
    ComPtr<ID3D11Texture2D> target;
    std::array<ComPtr<ID3D11Texture2D>, frames> staging;
    Harness() {
        const auto start = Stamp::now();
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                  nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 WARP device");
        expect(swcompile::api().pinned, "Pinned FXC DLL missing beside verification executable");
        renderer = std::make_unique<Renderer>(device.Get(), context.Get(), W, H, false);
        ComPtr<ID3D11Resource> resource;
        renderer->rt->GetResource(&resource);
        check(resource.As(&target), "D3D11 preview texture");
        D3D11_TEXTURE2D_DESC desc{};
        target->GetDesc(&desc);
        expect(desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM, "Unexpected D3D11 readback format");
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (auto& surface : staging) check(device->CreateTexture2D(&desc, nullptr, &surface), "D3D11 staging texture");
        elapsed("device-and-resources", start);
    }
    void run(const shader_source::Loaded& loaded, bool fixture, swverify::Cache& cache) {
        auto start = Stamp::now();
        const bool native = loaded.type == shader_source::Kind::Hlsl;
        if (native) {
            const auto metadata = swcolor::authored_metadata(loaded.source);
            const auto wrapped = swnative::wrap(loaded.source, metadata);
            auto code = native_bytecode(cache, wrapped);
            renderer->wrappedPixel = wrapped;
            elapsed("native-compile-or-cache", start);
            start = Stamp::now();
            renderer->load_text(loaded.source, {}, code);
        } else renderer->load_prepared(loaded);
        if (native) container(renderer->pixelBytes);
        elapsed("pipeline-or-graph-install", start);
        const auto count = fixture ? 1u : frames;
        // Keep both staging copies in flight, then map. No per-draw Flush or
        // staging allocation, and graph feedback still advances sequentially.
        start = Stamp::now();
        for (unsigned frame = 0; frame < count; ++frame) {
            const float clear[4] = {0, 0, 0, 0};
            context->ClearRenderTargetView(renderer->rt.Get(), clear);
            renderer->render(constants(frame));
            context->OMSetRenderTargets(0, nullptr, nullptr);
            context->CopyResource(staging[frame].Get(), target.Get());
        }
        elapsed("record-and-copy-batch", start);
        for (unsigned frame = 0; frame < count; ++frame) {
            start = Stamp::now();
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context->Map(staging[frame].Get(), 0, D3D11_MAP_READ, 0, &mapped), "D3D11 staging map");
            elapsed("map-wait", start);
            start = Stamp::now();
            std::string image(W * H * 4u, '\0');
            for (UINT row = 0; row < H; ++row)
                std::memcpy(image.data() + size_t(row) * W * 4, static_cast<const char*>(mapped.pData) + size_t(row) * mapped.RowPitch, W * 4);
            context->Unmap(staging[frame].Get(), 0);
            elapsed("readback", start);
            pixels(image, fixture, native);
        }
        check(device->GetDeviceRemovedReason(), "D3D11 device removed");
    }
};
#endif
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc < 2) throw std::runtime_error("usage: shader_verify_test --fixture-only | NATIVE_SHADER [NATIVE_SHADER ...]");
        const bool fixtureOnly = argc == 2 && std::wstring_view(argv[1]) == L"--fixture-only";
        const auto start = Stamp::now();
        {
            Harness harness;
            auto cache = make_cache();
            const shader_source::Loaded red{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}", {}};
            harness.run(red, true, cache);
            // A separate graph fixture proves real buffer-to-image execution,
            // not merely native pixel installation or valid-looking bytecode.
            shader_source::Loaded graph{shader_source::Kind::Graph, R"(
swg 1
buffer A rgba16f size 8 8
pass A
void mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}
image
// @shaderwall channel 0 buffer A nearest clamp
void mainImage(out float4 c,float2 p){c=swFetch(0,int2(0,0),0);}
)", {}};
            prepare_graph(graph, cache);
            harness.run(graph, true, cache);
            if (!fixtureOnly) {
#ifdef SW_VERIFY_D3D12
                std::vector<fs::path> paths;
                for (int i = 1; i < argc; ++i) paths.emplace_back(argv[i]);
                harness.run_paths(paths, cache);
#else
                for (int i = 1; i < argc; ++i) {
                    const fs::path path(argv[i]);
                    std::cout << "SHADER " << swutf8::path(path) << '\n';
                    harness.run(prepare(path, cache), false, cache);
                }
#endif
            }
#ifdef SW_VERIFY_D3D12
            else if (harness.width > 1) {
                harness.batch_fixtures(cache, 1);
                harness.batch_fixtures(cache, harness.width);
            }
            harness.finish();
#endif
            std::cout << "SHADER CACHE " << backend << " hits=" << cache.hits << " misses=" << cache.misses << " enabled=" << cache.enabled() << '\n';
        }
        elapsed("total", start);
        std::cout << "PASS " << backend << " production offscreen draw/readback\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << backend << ": " << e.what() << '\n';
        return 1;
    }
}

// No shell mutation, no real tray icon, no registry writes, no visible windows.
#define wmain shaderwall_unused_entry
#include <cstdio>
#include "main.cpp"
#undef wmain
#include <cstdio>
#include <cassert>
#include <cstdio>
#include <type_traits>
static_assert(!std::is_copy_constructible_v<Renderer::SurfaceCandidate>);
static_assert(!std::is_copy_assignable_v<Renderer::SurfaceCandidate>);
static_assert(!std::is_copy_constructible_v<swgraph::Graph>);
static_assert(!std::is_copy_constructible_v<swgraph::ComScope>);
int main() {
    using namespace swmulti_win;
    using swcolor::SurfaceFormat;
    // Mutual exclusion is tested with a private named mutex rather than the live desktop lease.
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = instance;
    wc.lpszClassName = L"ShaderWallMultiHiddenTest";
    assert(RegisterClassW(&wc));
    auto a = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE, wc.lpszClassName, L"Private A", WS_POPUP, 0, 0, 64, 32, nullptr, nullptr, instance, nullptr);
    auto b = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE, wc.lpszClassName, L"Private B", WS_POPUP, 0, 0, 32, 16, nullptr, nullptr, instance, nullptr);
    assert(a && b && !IsWindowVisible(a) && !IsWindowVisible(b));
    {
        using swtray::Interaction;
        assert(swtray::interaction(true, MAKELPARAM(NIN_SELECT, 1)) == Interaction::Activate);
        assert(swtray::interaction(true, MAKELPARAM(NIN_KEYSELECT, 1)) == Interaction::Activate);
        assert(swtray::interaction(true, MAKELPARAM(WM_CONTEXTMENU, 1)) == Interaction::Context);
        assert(swtray::interaction(true, MAKELPARAM(WM_MOUSEMOVE, 1)) == Interaction::Ignore);
        assert(swtray::interaction(false, WM_LBUTTONUP) == Interaction::Activate);
        assert(swtray::interaction(false, WM_RBUTTONUP) == Interaction::Context);
        swtray::Tray tray(a);
        tray.canEdit = tray.canStartup = tray.startupEnabled = true;
        tray.items = {{L"ES07D03", false}, {L"DELL S3225QC", true}};
        auto menu = tray.create_menu();
        // Rotation adds three commands in their own group between Retry and Start
        // at sign-in: Previous, Next and Pause rotation. They stay distinct from the
        // rendering pause commands so the two intents cannot be confused.
        assert(menu && GetMenuItemCount(menu) == 15);
        for (UINT pos : {2u, 5u, 9u, 11u, 13u}) assert(GetMenuState(menu, pos, MF_BYPOSITION) & MF_SEPARATOR);
        assert(GetMenuItemID(menu, 0) == swtray::pause_all);
        assert(GetMenuItemID(menu, 3) == swtray::reload);
        assert(GetMenuItemID(menu, 4) == swtray::retry);
        assert(GetMenuItemID(menu, 6) == swtray::previous);
        assert(GetMenuItemID(menu, 7) == swtray::next);
        assert(GetMenuItemID(menu, 8) == swtray::pause_cycling);
        assert(GetMenuItemID(menu, 10) == swtray::startup);
        assert(GetMenuItemID(menu, 12) == swtray::edit);
        assert(GetMenuItemID(menu, 14) == swtray::quit);
        assert(GetMenuDefaultItem(menu, FALSE, 0) == swtray::edit);
        assert(GetMenuState(menu, swtray::retry, MF_BYCOMMAND) & MF_GRAYED);
        assert(GetMenuState(menu, swtray::startup, MF_BYCOMMAND) & MF_CHECKED);
        // canCycle is false here, so the rotation commands are offered but disabled:
        // a fixed wallpaper must not present controls it cannot honour.
        assert(GetMenuState(menu, swtray::next, MF_BYCOMMAND) & MF_GRAYED);
        assert(GetMenuState(menu, swtray::previous, MF_BYCOMMAND) & MF_GRAYED);
        assert(GetMenuState(menu, swtray::pause_cycling, MF_BYCOMMAND) & MF_GRAYED);
        auto sub = GetSubMenu(menu, 1);
        assert(sub && GetMenuItemCount(sub) == 2);
        assert(!(GetMenuState(sub, 0, MF_BYPOSITION) & MF_CHECKED));
        assert(GetMenuState(sub, 1, MF_BYPOSITION) & MF_CHECKED);
        DestroyMenu(menu);
        tray.canRetry = true;
        menu = tray.create_menu();
        assert(menu && !(GetMenuState(menu, swtray::retry, MF_BYCOMMAND) & MF_GRAYED));
        DestroyMenu(menu);
        // With rotation available the commands enable, and the pause command shows
        // its own checked state rather than the rendering pause.
        tray.canCycle = tray.cyclingPaused = true;
        menu = tray.create_menu();
        assert(menu && !(GetMenuState(menu, swtray::next, MF_BYCOMMAND) & MF_GRAYED));
        assert(GetMenuState(menu, swtray::pause_cycling, MF_BYCOMMAND) & MF_CHECKED);
        assert(!(GetMenuState(menu, swtray::pause_all, MF_BYCOMMAND) & MF_CHECKED));
        DestroyMenu(menu);
        tray.items[1].hasPlaylist = tray.items[1].canNext = true;
        tray.items[1].cyclingPaused = true;
        menu = tray.create_menu();
        auto displays = GetSubMenu(menu, 9);
        auto commands = displays ? GetSubMenu(displays, 0) : nullptr;
        assert(commands && GetMenuItemID(commands, 1) == swtray::first_playlist + swtray::playlist_stride + 1);
        assert(GetMenuState(commands, 0, MF_BYPOSITION) & MF_GRAYED);
        assert(GetMenuState(commands, 2, MF_BYPOSITION) & MF_CHECKED);
        DestroyMenu(menu);
        // Settings identity is scoped to a normalised profile, not a display slot.
        assert(sweditor::settings_tag(fs::path(L"C:\\Fixture\\Profile.toml")) == sweditor::settings_tag(fs::path(L"c:\\fixture\\.\\profile.toml")));
        assert(sweditor::settings_tag(fs::path(L"C:\\Fixture\\Profile.toml")) != sweditor::settings_tag(fs::path(L"C:\\Fixture\\Other.toml")));
    }
    // An invalid monitor must fail the callback without allowing a C++
    // exception to cross the Win32 enumeration boundary.
    MonitorEnumeration failedInventory;
    assert(!monitorCb(nullptr, nullptr, nullptr, reinterpret_cast<LPARAM>(&failedInventory)));
    assert(failedInventory.displays.empty() && failedInventory.failure);
    bool enumRejected = false;
    try {
        std::rethrow_exception(failedInventory.failure);
    } catch (const MonitorEnumerationError&) {
        enumRejected = true;
    }
    assert(enumRejected);
    auto ds = monitors();
    assert(!ds.empty());
    GpuPool pool;
    auto gpu = pool.get(ds[0]);
    auto sameGpu = pool.get(ds[0]);
    assert(gpu.get() == sameGpu.get());
    {
        Renderer first(a, 64, 32, 64, 32, false, SurfaceFormat::SDR8, gpu);
        Renderer second(b, 32, 16, 32, 16, false, SurfaceFormat::ScRGB16, sameGpu);
        assert(first.dev.Get() == second.dev.Get() && first.ctx.Get() == second.ctx.Get() && first.vs.Get() == second.vs.Get());
        assert(first.swap.Get() != second.swap.Get() && first.rt.Get() != second.rt.Get() && first.cb.Get() != second.cb.Get());
        DXGI_SWAP_CHAIN_DESC1 sa{}, sb{};
        assert(SUCCEEDED(first.swap->GetDesc1(&sa)) && SUCCEEDED(second.swap->GetDesc1(&sb)));
        assert(sa.Format == DXGI_FORMAT_B8G8R8A8_UNORM && sb.Format == DXGI_FORMAT_R16G16B16A16_FLOAT);
        assert(sa.Width == 64 && sb.Width == 32);
        DWORD flags = 0;
        assert(first.ready && second.ready && first.ready != second.ready);
        assert(GetHandleInformation(first.ready, &flags) && GetHandleInformation(second.ready, &flags));
        assert(sa.BufferCount == sb.BufferCount && sa.SwapEffect == sb.SwapEffect && sa.Flags == sb.Flags);
        first.load_text("void mainImage(out float4 c,float2 p){c=float4(.1,.2,.3,1);}");
        second.load_text("void mainImage(out float4 c,float2 p){c=float4(2,3,4,1);}");
        assert(first.ps && second.ps);
        const auto sameSource = "void mainImage(out float4 c,float2 p){c=float4(.1,.2,.3,1);}";
        Renderer third(gpu->dev.Get(), gpu->ctx.Get(), 16, 8, false, false, gpu);
        third.load_text(sameSource);
        assert(first.ps.Get() == third.ps.Get() && first.cb.Get() != third.cb.Get() && first.vs.Get() == third.vs.Get());
        // Raw DXBC preparation must not duplicate the snapshot or change its ABI.
        shader_source::TempFile raw;
        auto rawPath = raw.path;
        rawPath += L".dxbc";
        fs::rename(raw.path, rawPath);
        raw.path = std::move(rawPath);
        const auto blob = compile(swnative::wrap(sameSource), "ps_5_0");
        const std::string bytes(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
        shader_source::write(raw.path, bytes);
        const auto loaded = shader_source::prepare(raw.path, nullptr);
        assert(loaded.source == bytes && loaded.bytecode.empty());
        assert(&loaded.compiled_bytes() == &loaded.source);
        third.load_prepared(loaded);
        assert(third.ps.Get() == first.ps.Get());
        // Dropping the final lease during a replacement releases its exact-byte
        // key immediately, without waiting for another shader or texture lookup.
        const auto cachedShaders = gpu->immutable.shaders.count();
        const auto cachedBytes = gpu->immutable.shaders.key_bytes();
        first.load_text("void mainImage(out float4 c,float2 p){c=float4(.71,.31,.11,1);}");
        assert(gpu->immutable.shaders.count() == cachedShaders + 1);
        first.render({64, 32, 1, 0, 0, 0, {0, 0}});
        ComPtr<ID3D11PixelShader> bound;
        first.ctx->PSGetShader(&bound, nullptr, nullptr);
        assert(bound.Get() == first.ps.Get());
        bound.Reset();
        first.load_text(sameSource);
        first.ctx->PSGetShader(&bound, nullptr, nullptr);
        assert(!bound);
        assert(gpu->immutable.shaders.count() == cachedShaders);
        assert(gpu->immutable.shaders.key_bytes() == cachedBytes);
        assert(first.ps.Get() == third.ps.Get());
        HANDLE previousReady = first.ready;
        auto* oldShader = first.ps.Get();
        auto* oldVisual = first.visual.Get();
        auto* otherSwap = second.swap.Get();
        swops::presented_ok(first);
        first.reconfigure(48, 24, 64, 32, SurfaceFormat::SDR8, nullptr);
        assert(first.w == 48 && first.h == 24 && first.ps.Get() == oldShader && first.visual.Get() == oldVisual && first.needs_frame() && second.swap.Get() == otherSwap);
        assert(first.ready && first.ready != previousReady && GetHandleInformation(first.ready, &flags));
        shader_source::Loaded invalid{shader_source::Kind::Hlsl, "invalid shader", {}};
        auto* before = first.swap.Get();
        HANDLE beforeReady = first.ready;
        bool rejected = false;
        try {
            first.reconfigure(24, 12, 64, 32, SurfaceFormat::ScRGB16, &invalid);
        } catch (const std::exception&) {
            rejected = true;
        }
        assert(rejected && first.swap.Get() == before && first.ready == beforeReady && first.ps.Get() == oldShader && first.w == 48 && !swcolor::hdr_surface(first.surface));
        shader_source::Loaded hdrCode{shader_source::Kind::Hlsl, sameSource, {}};
        first.reconfigure(32, 16, 64, 32, SurfaceFormat::ScRGB16, &hdrCode);
        assert(first.surface == SurfaceFormat::ScRGB16 && first.w == 32 && first.visual.Get() == oldVisual && second.swap.Get() == otherSwap);
        DXGI_SWAP_CHAIN_DESC1 changed{};
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == DXGI_FORMAT_R16G16B16A16_FLOAT);
        first.reconfigure(64, 32, 64, 32, SurfaceFormat::SDR10, &hdrCode);
        assert(first.surface == SurfaceFormat::SDR10 && first.ps.Get() == third.ps.Get());
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == DXGI_FORMAT_R10G10B10A2_UNORM && changed.AlphaMode == DXGI_ALPHA_MODE_IGNORE);
        {
            first.load_text("void mainImage(out float4 c,float2 p){c=float4((512+floor(p.x))/1023.0,0.25,0.75,1);}");
            first.render({64, 32, 1, 0, 0, 0, {0, 0}});
            first.ctx->OMSetRenderTargets(0, nullptr, nullptr);
            ComPtr<ID3D11Texture2D> back, staging;
            assert(SUCCEEDED(first.swap->GetBuffer(0, IID_PPV_ARGS(&back))));
            D3D11_TEXTURE2D_DESC td{};
            back->GetDesc(&td);
            td.Usage = D3D11_USAGE_STAGING;
            td.BindFlags = 0;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            td.MiscFlags = 0;
            assert(SUCCEEDED(first.dev->CreateTexture2D(&td, nullptr, &staging)));
            first.ctx->CopyResource(staging.Get(), back.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            assert(SUCCEEDED(first.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
            const auto* pixels = static_cast<const uint32_t*>(mapped.pData);
            for (unsigned x = 0; x < 64; ++x) {
                const auto value = pixels[x];
                assert((value & 1023u) == 512 + x);
                assert(((value >> 10) & 1023u) == 256);
                assert(((value >> 20) & 1023u) == 767);
                assert((value >> 30) == 3);
            }
            first.ctx->Unmap(staging.Get(), 0);
            first.load_text(sameSource);
        }
        first.reconfigure(48, 24, 64, 32, SurfaceFormat::SDR10, nullptr);
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == DXGI_FORMAT_R10G10B10A2_UNORM);
        assert(first.ps.Get() == third.ps.Get());
        first.reconfigure(64, 32, 64, 32, SurfaceFormat::SDR8, nullptr);
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == DXGI_FORMAT_B8G8R8A8_UNORM);
        assert(!swcolor::hdr_surface(first.surface) && first.ps.Get() == third.ps.Get());
        // Surface mode changes must not reload the shader or reset its graph.
        const auto* retained = first.ps.Get();
        const auto physical = swcolor::describe({swcolor::Mode::HDR, 200, 1000});
        const auto automatic = swcolor::select_presentation(physical, true, true);
        assert(first.apply_presentation(automatic, 64, 32));
        assert(first.surface == SurfaceFormat::ScRGB16 && first.ps.Get() == retained && first.displayInfo.hdr);
        assert(!first.apply_presentation(automatic, 64, 32));
        assert(first.apply_presentation(swcolor::select_presentation(physical, false, true), 64, 32));
        assert(first.surface == SurfaceFormat::SDR10 && first.ps.Get() == retained && !first.displayInfo.hdr);
        const auto pqTarget = swcolor::select_presentation(physical, true, true, false, true);
        assert(first.apply_presentation(pqTarget, 64, 32));
        assert(swcolor::hdr_surface(first.surface) && first.requestedSurface == SurfaceFormat::PQ10 && first.ps.Get() == retained);
        assert(first.displayInfo.encoding == (first.surface == SurfaceFormat::PQ10 ? swcolor::SurfaceEncoding::PQ2020 : swcolor::SurfaceEncoding::AbsoluteScRGB));
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == (first.surface == SurfaceFormat::PQ10 ? swhdr::pqFormat : swhdr::format));
        auto* pqSwap = first.swap.Get();
        assert(!first.apply_presentation(pqTarget, 64, 32) && first.swap.Get() == pqSwap);
        assert(first.apply_presentation(automatic, 64, 32) && first.surface == SurfaceFormat::ScRGB16 && first.requestedSurface == SurfaceFormat::ScRGB16);
        const auto wcgTarget = swcolor::select_presentation(swcolor::describe({swcolor::Mode::WCG}), true, true);
        assert(first.apply_presentation(wcgTarget, 64, 32));
        assert(first.surface == SurfaceFormat::LinearSDR16 && first.displayInfo.encoding == swcolor::SurfaceEncoding::RelativeLinear && first.ps.Get() == retained);
        assert(SUCCEEDED(first.swap->GetDesc1(&changed)) && changed.Format == DXGI_FORMAT_R16G16B16A16_FLOAT);
        assert(!first.apply_presentation(wcgTarget, 64, 32));
        // sRGB 0.5 decodes to ~0.214041, not encoded 0.5 or absolute HDR white.
        first.load_text("void mainImage(out float4 c,float2 p){c=float4(.5,1,0,1);}");
        first.render({64, 32, 1, 0, 0, 0, {0, 0}});
        first.ctx->OMSetRenderTargets(0, nullptr, nullptr);
        ComPtr<ID3D11Texture2D> wcgBack, wcgStaging;
        assert(SUCCEEDED(first.swap->GetBuffer(0, IID_PPV_ARGS(&wcgBack))));
        D3D11_TEXTURE2D_DESC wcgDesc{};
        wcgBack->GetDesc(&wcgDesc);
        wcgDesc.Usage = D3D11_USAGE_STAGING;
        wcgDesc.BindFlags = 0;
        wcgDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        wcgDesc.MiscFlags = 0;
        assert(SUCCEEDED(first.dev->CreateTexture2D(&wcgDesc, nullptr, &wcgStaging)));
        first.ctx->CopyResource(wcgStaging.Get(), wcgBack.Get());
        D3D11_MAPPED_SUBRESOURCE wcgMapped{};
        assert(SUCCEEDED(first.ctx->Map(wcgStaging.Get(), 0, D3D11_MAP_READ, 0, &wcgMapped)));
        const auto* wcgPixel = static_cast<const uint16_t*>(wcgMapped.pData);
        assert(std::abs(int(wcgPixel[0]) - 0x32d9) <= 1 && wcgPixel[1] == 0x3c00 && wcgPixel[2] == 0 && wcgPixel[3] == 0x3c00);
        first.ctx->Unmap(wcgStaging.Get(), 0);
        assert(first.apply_presentation(swcolor::select_presentation(physical, false, true), 64, 32));
        assert(first.surface == SurfaceFormat::SDR10 && first.displayInfo.encoding == swcolor::SurfaceEncoding::SRGB);
        swp::Package feedback;
        auto pass = [](uint32_t id, const char* source) {
            swp::Pass p;
            p.id = id;
            p.channels[0] = {1, 0, 0, 0};
            auto blob = compile(source, "ps_5_0");
            p.code.assign(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
            return p;
        };
        feedback.passes.push_back(pass(0, "Texture2D<float4> buf:register(t3); float4 main(float4 p:SV_Position):SV_Target {return buf.Load(int3(0,0,0))+float4(.125,0,0,0);}"));
        feedback.passes.push_back(pass(4, "Texture2D<float4> buf:register(t3); float4 main(float4 p:SV_Position):SV_Target {return float4(buf.Load(int3(0,0,0)).r,0,0,1);}"));
        first.graph = std::make_unique<swgraph::Graph>(first.dev.Get(), first.ctx.Get(), first.w, first.h, feedback);
        first.render({64, 32, 1, 0, 0, 0, {0, 0}});
        auto* retainedGraph = first.graph.get();
        assert(first.apply_presentation(automatic, 64, 32) && first.graph.get() == retainedGraph);
        first.render({64, 32, 1, 1, 1, 1, {0, 0}});
        // The second feedback iteration must contain .25, not the reset value .125.
        ComPtr<ID3D11Texture2D> graphBack, graphStaging;
        assert(SUCCEEDED(first.swap->GetBuffer(0, IID_PPV_ARGS(&graphBack))));
        D3D11_TEXTURE2D_DESC graphDesc{};
        graphBack->GetDesc(&graphDesc);
        graphDesc.Usage = D3D11_USAGE_STAGING;
        graphDesc.BindFlags = 0;
        graphDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        graphDesc.MiscFlags = 0;
        assert(SUCCEEDED(first.dev->CreateTexture2D(&graphDesc, nullptr, &graphStaging)));
        first.ctx->CopyResource(graphStaging.Get(), graphBack.Get());
        D3D11_MAPPED_SUBRESOURCE graphMapped{};
        assert(SUCCEEDED(first.ctx->Map(graphStaging.Get(), 0, D3D11_MAP_READ, 0, &graphMapped)));
        assert(*static_cast<const uint16_t*>(graphMapped.pData) == 0x3400);
        first.ctx->Unmap(graphStaging.Get(), 0);
    }
    assert(DestroyWindow(a) && DestroyWindow(b));
    // Wait for just the ready output; another output's event is not consumed.
    Runtime runtime;
    assert(runtime.stop.h);
    stopEvent = runtime.stop.h;
    Output x, y;
    Handle h1(CreateEventW(nullptr, FALSE, FALSE, nullptr)), h2(CreateEventW(nullptr, FALSE, TRUE, nullptr));
    assert(h1.h && h2.h);
    std::vector<HANDLE> handles{stopEvent, h1.h, h2.h};
    std::vector<Output*> owners{&x, &y};
    runtime.wait(handles, Clock::now() + std::chrono::milliseconds(100), owners, true);
    assert(!x.reserved && y.reserved);
    assert(WaitForSingleObject(h2.h, 0) == WAIT_TIMEOUT);
    assert(SetEvent(h1.h));
    handles = {stopEvent, h1.h};
    owners = {&x};
    runtime.wait(handles, Clock::now() + std::chrono::milliseconds(100), owners, false);
    assert(x.reserved);
    // Actual output switch bookkeeping without desktop presentation or a real profile.
    {
        shader_source::TempFile good, bad;
        auto give_extension = [](shader_source::TempFile& f) {auto dest=f.path;dest+=L".hlsl";fs::rename(f.path,dest);f.path=std::move(dest); };
        give_extension(good);
        give_extension(bad);
        shader_source::write(good.path, "void mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}");
        shader_source::write(bad.path, "invalid shader");
        Output output;
        output.renderer = std::make_unique<Renderer>(gpu->dev.Get(), gpu->ctx.Get(), 32, 16, false);
        output.lastGood = std::make_unique<shader_source::Loaded>(shader_source::Loaded{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}", {}});
        output.renderer->load_prepared(*output.lastGood);
        output.path = L"old.hlsl";
        output.frame = 17;
        output.animation = 5;
        swops::presented_ok(*output.renderer);
        auto* previous = output.lastGood.get();
        auto* shader = output.renderer->ps.Get();
        auto* renderer = output.renderer.get();
        output.pendingPath = bad.path;
        output.requestedShader = swutf8::path(bad.path);
        bool failed = false;
        try {
            output.switch_shader();
        } catch (const std::exception&) {
            failed = true;
        }
        assert(failed && output.lastGood.get() == previous && output.renderer->ps.Get() == shader && output.path == L"old.hlsl" && output.frame == 17 && output.animation == 5 && !output.renderer->needs_frame());
        output.pendingPath = good.path;
        output.requestedShader = swutf8::path(good.path);
        output.switch_shader();
        assert(output.renderer.get() == renderer && output.path == good.path && output.frame == 0 && output.animation == 0 && output.renderer->needs_frame() && output.lastGood->source == shader_source::read(good.path));
    }
    {
        Output output;
        output.renderer = std::make_unique<Renderer>(gpu->dev.Get(), gpu->ctx.Get(), 32, 16, false);
        output.lastGood = std::make_unique<shader_source::Loaded>(shader_source::Loaded{shader_source::Kind::Hlsl,
            "// @shaderwall param float gain .5 0 1 \"Gain\"\nvoid mainImage(out float4 c,float2 p){c=float4(swParam_gain,0,0,1);}", {}});
        output.path = L"parameter-test.hlsl";
        output.settings.shader = swutf8::path(output.path);
        output.settings.parameters = {{"gain", .25f}};
        output.renderer->load_prepared(*output.lastGood, output.settings.parameters);
        output.frame = 21;
        output.animation = 7;
        output.resolution.current = .25;
        swops::presented_ok(*output.renderer);
        auto* previous = output.lastGood.get();
        auto* shader = output.renderer->ps.Get();
        auto* renderer = output.renderer.get();
        auto* constants = output.renderer->inputs.parameters.Get();
        auto queue = [&](float gain) {
            output.pendingPath = output.path;
            output.pendingParameters = swparam::Overrides{{"gain", gain}};
            output.requestedShader = output.settings.shader;
        };
        assert(output.renderer->inputs.values.at(0).words[0] == swparam::bits(.25f));
        queue(.75f);
        output.switch_shader();
        assert(output.lastGood.get() == previous && output.renderer.get() == renderer && renderer->ps.Get() == shader && renderer->inputs.parameters.Get() == constants);
        assert(output.frame == 21 && output.animation == 7 && output.resolution.current == .25 && renderer->needs_frame());
        assert(renderer->inputs.values.at(0).words[0] == swparam::bits(.75f));
        swops::presented_ok(*renderer);
        queue(2.f);
        bool rejected = false;
        try {
            output.switch_shader();
        } catch (const std::exception&) {
            rejected = true;
        }
        assert(rejected && !renderer->needs_frame() && output.frame == 21 && output.animation == 7);
        assert(renderer->inputs.values.at(0).words[0] == swparam::bits(.75f) && std::get<float>(output.settings.parameters.at(0).second) == .75f);
        output.pendingPath = output.path;
        output.pendingParameters = swparam::Overrides{};
        output.requestedShader = output.settings.shader;
        output.switch_shader();
        assert(output.settings.parameters.empty() && renderer->needs_frame() && renderer->inputs.values.at(0).words[0] == swparam::bits(.5f));
        assert(output.frame == 21 && output.animation == 7 && output.resolution.current == .25);
        swpersonal::Store store;
        const std::string preset = "{00000000-0000-0000-0000-000000000001}";
        store.presets.push_back({preset, "bundled:aurora", {"Custom", {{"gain", .75f}}}});
        output.presetStore = &store;
        swplaylist::Playlist playlist;
        output.playback = std::make_unique<swplaylist::Session>(playlist, 1);
        auto lookup = [&](std::string_view ref, bool) -> std::optional<swselection::Asset> {
            if (ref == swselection::defaultWallpaper || ref == "bundled:aurora") return swselection::Asset{"bundled:aurora", output.path};
            return {};
        };
        auto schema = [&](const fs::path&) { return renderer->inputs.schema; };
        auto publish = [&] {
            assert(output.playbackRequest && output.pendingPath);
            output.switch_shader();
            output.settle_playlist(Clock::now(), true);
        };
        output.poll_playlist(Clock::now(), true, false, lookup, schema);
        publish();
        assert(output.activeOccurrence == playlist.items[0].id && output.settings.parameters.empty());
        playlist.items[0].selection = {"bundled:aurora", {swselection::PresetKind::User, preset}};
        output.playback->configure(playlist, Clock::now());
        output.poll_playlist(Clock::now(), false, false, lookup, schema);
        assert(!output.pendingPath);
        output.poll_playlist(Clock::now(), true, false, lookup, schema);
        publish();
        assert(renderer->inputs.values.at(0).words[0] == swparam::bits(.75f));
        assert(output.activeOccurrence == playlist.items[0].id && renderer->ps.Get() == shader && output.frame == 21 && output.animation == 7);
    }
    // Diagnostic lease only allocates aggregate queries; never presents or changes cadence.
    {
        Output output;
        output.renderer = std::make_unique<Renderer>(gpu->dev.Get(), gpu->ctx.Get(), 32, 16, false);
        auto& r = *output.renderer;
        r.load_text("void mainImage(out float4 c,float2 p){c=float4(iTime,.2,.3,1);}");
        assert(!r.timing);
        output.diagnostic_lease(true);
        assert(r.timing && r.timing->valid);
        for (bool pass : r.timing->passes) assert(!pass);
        r.render(Constants{32, 16, 1, 1, 0, 0, {0, 0}}, 0);
        r.ctx->Flush();
        for (unsigned i = 0; i < 200 && output.diagGpu.count == 0; ++i) {
            r.timing->poll(r.ctx.Get(), [&](int, uint64_t, double ms) { output.diagGpu.add(ms); });
            if (!output.diagGpu.count) Sleep(10);
        }
        assert(output.diagGpu.count == 1 && output.diagGpu.mean() >= 0);
        output.diagnostic_lease(false);
        assert(!r.timing && !output.diagActive && output.diagGpu.count == 0);
        output.budget.reset(30, 4);
        output.sync_budget_timing();
        assert(r.adaptive && r.timing && r.timing->valid);
        auto* existing = r.timing.get();
        output.sync_budget_timing();
        assert(r.timing.get() == existing);
        output.diagnostic_lease(true);
        output.diagnostic_lease(false);
        assert(r.timing.get() == existing);
        output.diagnostic_lease(true);
        output.budget.reset(30, 0);
        output.sync_budget_timing();
        assert(!r.adaptive && r.timing.get() == existing);
        output.diagnostic_lease(false);
        assert(!r.timing);
        output.budget.reset(30, 4);
        output.sync_budget_timing();
        assert(r.adaptive && r.timing && r.timing->valid);
        output.budget.reset(30, 0);
        output.sync_budget_timing();
        assert(!r.adaptive && !r.timing);
    }
    assert(SetEvent(runtime.stop.h));
    handles = {stopEvent};
    owners.clear();
    runtime.wait(handles, Clock::now() + std::chrono::seconds(1), owners, false);
    assert(WaitForSingleObject(runtime.stop.h, 0) == WAIT_OBJECT_0);
    std::cout << "PASS: shared adapter/context/VS, separate SDR/HDR surfaces, readiness selection and cancellation (no presents)\n";
}

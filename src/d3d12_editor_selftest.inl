// Included inside the editor's anonymous namespace, after the shared preview
// types. Exercises actual ImGui texture IDs and the UI command list on WARP.
void native_editor_self_test(sw12::EditorGpu& gpu) {
    auto expect = [](bool b, const char* why) {if(!b)throw std::runtime_error(why); };
    shader_source::Loaded red{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}", {}};
    auto p = std::make_unique<swpreview::DirectPreview>(&gpu, nullptr, red);
    expect(p->renderer->shared == gpu.shared && p->renderer->offscreen->sampleOnly && !p->renderer->offscreen->readback, "Live preview allocated a readback bridge");
    auto draw = [&](swpreview::DirectPreview* preview, bool capture = true) {
        gpu.begin();
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        auto* dl = ImGui::GetBackgroundDrawList();
        if (preview) {
            preview->tick(Clock::now());
            expect(preview->frame != 0, "No preview frame");
            dl->AddImage(gpu.use(preview->image), ImVec2(16, 16), ImVec2(112, 112));
        }
        const unsigned char green[]{0, 255, 0, 255};
        auto thumb = gpu.upload(green, 1, 1);
        const auto t = gpu.use(thumb);
        dl->AddImage(t, ImVec2(128, 16), ImVec2(224, 112));
        // Raw texture ID already in the draw list, but its owner is discarded.
        // The frame slot must retain the SRV and upload until GPU completion.
        thumb.reset();
        ImGui::Render();
        const float clear[]{0, 0, 0, 1};
        gpu.render(ImGui::GetDrawData(), clear, false);
        if (capture) return gpu.capture();
        return sw12::EditorCapture{};
    };
    auto at = [](const sw12::EditorCapture& c, UINT x, UINT y) {
        if (x >= c.width || y >= c.height) throw std::runtime_error("Small editor fixture surface");
        const auto* p = reinterpret_cast<const unsigned char*>(c.rgba.data()) + (size_t(y) * c.width + x) * 4;
        return std::array<unsigned char, 4>{p[0], p[1], p[2], p[3]};
    };
    auto shot = draw(p.get());
    expect(at(shot, 64, 64) == std::array<unsigned char, 4>{255, 0, 0, 255}, "Direct preview red mismatch");
    expect(at(shot, 176, 64) == std::array<unsigned char, 4>{0, 255, 0, 255}, "Thumbnail SRV mismatch");
    expect(p->complete() && !p->renderer->needs_frame(), "Static preview completion/latch");
    auto pipeline = p->renderer->pipeline;
    auto invalid = red;
    invalid.source = "invalid shader";
    bool rejected = false;
    try {
        p->load(invalid);
    } catch (const std::exception&) {
        rejected = true;
    }
    expect(rejected && p->renderer->pipeline == pipeline, "Invalid preview replacement changed pipeline");
    auto blue = red;
    blue.source = "void mainImage(out float4 c,float2 p){c=float4(0,0,1,1);}";
    expect(p->load(blue), "Blue preview load failed");
    shot = draw(p.get());
    expect(at(shot, 64, 64) == std::array<unsigned char, 4>{0, 0, 255, 255}, "Blue preview mismatch");
    expect(p->complete(), "Blue preview completion");
    p->update_exposure(-1);
    shot = draw(p.get());
    auto dim = at(shot, 64, 64);
    expect(dim[0] == 0 && dim[1] == 0 && dim[2] >= 187 && dim[2] <= 189 && dim[3] == 255, "Preview exposure mismatch");
    expect(p->complete(), "Exposure preview completion");
    p->update_exposure(0);
    shader_source::Loaded graph{shader_source::Kind::Graph, "", {}};
    swp::Pass a, image;
    a.id = 0;
    a.width = a.height = 8;
    a.code = sw12::compile_bytes("float4 main():SV_Target{return float4(1,0,1,1);}", "ps_5_0");
    image.id = 4;
    image.channels[0] = {1, 0, 0, 0};
    image.code = sw12::compile_bytes("Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0));}", "ps_5_0");
    graph.graphPackage.passes = {a, image};
    graph.hasGraph = true;
    expect(p->load(graph), "Direct graph load");
    shot = draw(p.get());
    expect(at(shot, 64, 64) == std::array<unsigned char, 4>{255, 0, 255, 255}, "Direct graph preview mismatch");
    // Submit without synchronizing readback between frames; exercise allocator
    // reuse and pinning even if cache entries disappear immediately.
    for (unsigned i = 0; i < 12; ++i) draw(p.get(), false);
    p.reset();
    shot = draw(nullptr);
    expect(at(shot, 176, 64) == std::array<unsigned char, 4>{0, 255, 0, 255}, "Retired preview damaged thumbnail");
    {
        swpreview::DirectPreview thumb(&gpu, nullptr, true);
        expect(thumb.load(red), "Thumbnail load failed");
        thumb.tick(Clock::now());
        gpu.gpu.wait(thumb.renderer->last);
        expect(thumb.complete() && thumb.pixels.size() == 320u * 180 * 4, "Thumbnail readback failed");
        const auto* bytes = reinterpret_cast<const unsigned char*>(thumb.pixels.data());
        expect(bytes[0] == 255 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 255, "Thumbnail byte order");
    }
    gpu.drain();
    std::cout << "Native editor: direct preview, texture pinning, reload rollback, frame reuse and thumbnail RGBA PASS\n";
}

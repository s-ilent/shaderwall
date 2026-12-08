#pragma once
#include "d3d12_editor_gpu.h"
namespace swpreview {
struct DirectPreview {
    static constexpr UINT width = 320, height = 180;
    std::unique_ptr<sw12::SingleRenderer> renderer;
    std::shared_ptr<sw12::EditorTexture> image;
    Clock::time_point start{}, due{}, last{};
    uint32_t frame = 0, submitted = 0;
    bool pending = false, ended = false, thumbnail = false;
    double time = 0, exposureEV = 0;
    std::string pixels;
    DirectPreview(sw12::EditorGpu* device, void*, bool capture = false) : thumbnail(capture) {
        renderer = std::make_unique<sw12::SingleRenderer>(nullptr, width, height, width, height, false, swcolor::SurfaceFormat::SDR8, device->shared, false, nullptr, true, !capture);
        if (!capture) image = device->wrap(renderer->offscreen->texture.Get());
    }
    DirectPreview(sw12::EditorGpu* device, void* ctx, const shader_source::Loaded& source, const swparam::Overrides& values = {}) : DirectPreview(device, ctx) { load(source, values); }
    bool complete() {
        if (!pending) return true;
        if (thumbnail && !renderer->read_preview(pixels)) return false;
        if (!thumbnail && !renderer->slot_ready()) return false;
        pending = false;
        if (thumbnail) ++frame;
        return true;
    }
    bool load(const shader_source::Loaded& source, const swparam::Overrides& values = {}) {
        if (!complete()) return false;
        if (source.type == shader_source::Kind::Hlsl && !source.bytecode.empty()) {
            auto meta = swcolor::authored_metadata(source.source);
            renderer->install(source.bytecode, std::move(meta.schema), values, true);
        } else
            renderer->load_prepared(source, values);
        renderer->set_exposure(exposureEV);
        frame = submitted = 0;
        time = 0;
        ended = false;
        pixels.clear();
        start = due = last = Clock::now();
        return true;
    }
    void update_exposure(double ev) {
        if (renderer->set_exposure(ev)) {
            start = due = Clock::now();
            ended = false;
        }
        exposureEV = ev;
    }
    void update_parameters(const swparam::Overrides& values) {
        if (renderer->set_parameters(values)) {
            start = due = Clock::now();
            ended = false;
        }
    }
    void tick(Clock::time_point now, swparam::Cursor cursor = {}, bool continuous = false) {
        if (!complete()) return;
        if (!continuous && now - start >= std::chrono::seconds(15)) ended = true;
        if (ended || !renderer->needs_frame() || now < due) return;
        if (renderer->uses_cursor()) renderer->set_cursor(cursor);
        const auto dt = submitted ? std::max(0., std::min(.25, std::chrono::duration<double>(now - last).count())) : 0.;
        last = now;
        time += dt;
        renderer->draw({float(width), float(height), 1, float(time), float(dt), submitted, {0, 0}});
        ++submitted;
        pending = true;
        due = now + std::chrono::milliseconds(continuous ? 67 : 200);
        // UI draw is submitted later to the same direct queue: the transition
        // to PS_RESOURCE and draw precede UI sampling without a CPU wait.
        if (!thumbnail) ++frame;
    }
};
}
namespace swgallery {
using NativeThumb = std::shared_ptr<sw12::EditorTexture>;
using NativeThumbnailCache = Cache<NativeThumb>;
inline Image lookup(NativeThumbnailCache& cache, sw12::EditorGpu* device, const swlibrary::Entry& e) {
    auto* tex = cache.get(e.folder, [&](const auto& path) -> NativeThumb {try{auto pixels=swlibrary::thumbnail(path);return device->upload(pixels.data(),static_cast<UINT>(swlibrary::thumbWidth),static_cast<UINT>(swlibrary::thumbHeight));}catch(const std::exception&){return {};} });
    return {tex && *tex ? device->use(*tex) : ImTextureID_Invalid, tex != nullptr};
}
}

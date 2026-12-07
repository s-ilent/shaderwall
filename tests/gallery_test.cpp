#include "gallery_model.h"
#include "utf8_path.h"
#include <iostream>
#include <limits>
namespace g = swgallery;
int main() {
    unsigned checks = 0;
    auto expect = [&](bool b) {if(!b)throw std::runtime_error("Gallery assertion failed: "+std::to_string(checks+1));++checks; };
    std::vector<swlibrary::Entry> entries{{"a", "a/wallpaper.hlsl", "Quiet Aurora", true}, {"b", "b/wallpaper.swp", "Radial gradient", false}, {"c", "c/wallpaper.dxbc", "AURORA", false}, {"d", "d/wallpaper.hlsl", swutf8::bytes(u8"\u661f\u7a7a"), true}};
    expect(g::filtered_entries(entries, "", g::Mode::all) == std::vector<size_t>({0, 1, 2, 3}));
    expect(g::filtered_entries(entries, "aurora", g::Mode::all) == std::vector<size_t>({0, 2}));
    expect(g::filtered_entries(entries, "AuRoRa", g::Mode::hdr) == std::vector<size_t>({0}));
    expect(g::filtered_entries(entries, "", g::Mode::sdr) == std::vector<size_t>({1, 2}));
    expect(g::filtered_entries(entries, swutf8::bytes(u8"\u7a7a"), g::Mode::all) == std::vector<size_t>({3}));
    expect(g::filtered_entries(entries, "not present", g::Mode::all).empty());
    expect(g::layout(0, 8, 175).columns == 1);
    expect(g::layout(std::numeric_limits<float>::infinity(), 8, 175).width == 1);
    expect(g::layout(357, 8, 175).columns == 1);
    expect(g::layout(358, 8, 175).columns == 2);
    expect(g::layout(5000, 8, 175).columns == 6);
    for (int width = 1; width <= 2048; ++width) {
        auto l = g::layout(static_cast<float>(width), 8, 175);
        expect(l.columns >= 1 && l.columns <= 6 && l.width >= 1);
        expect(std::abs(l.width * static_cast<float>(l.columns) + 8.f * static_cast<float>(l.columns - 1) - static_cast<float>(width)) < .001f);
    }
    expect(g::rows(0, 3) == 0);
    expect(g::rows(1, 3) == 1);
    expect(g::rows(6, 3) == 2);
    expect(g::rows(7, 3) == 3);
    expect(g::rows(10, 0) == 0);
    g::Cache<int> cache;
    int calls = 0;
    auto load = [&](const auto& p) {++calls;return std::stoi(swutf8::path(p)); };
    auto key = [](size_t i) { return swlibrary::fs::path(std::to_string(i)); };
    cache.begin_frame();
    for (size_t i = 0; i < cache.uploadsPerFrame; ++i) {
        auto value = cache.get(key(i), load);
        expect(value && *value == static_cast<int>(i));
    }
    expect(cache.get(key(10), load) == nullptr);
    expect(cache.attempted() == 4);
    expect(cache.get(key(0), load) && calls == 4);
    cache.invalidate(key(0));
    expect(cache.get(key(0), load) && calls == 4); // still pinned for this draw
    cache.begin_frame();
    expect(cache.get(key(0), load) && calls == 5);
    expect(cache.attempted() == 1);
    for (size_t i = 4; i < cache.capacity; ++i) {
        if (i % 4 == 0) cache.begin_frame();
        expect(cache.get(key(i), load) != nullptr);
    }
    expect(cache.size() == cache.capacity);
    cache.begin_frame();
    for (size_t i = 0; i < cache.capacity; ++i) expect(cache.get(key(i), load) != nullptr);
    expect(cache.get(key(100), load) == nullptr);
    expect(cache.attempted() == 0); // all pinned
    cache.begin_frame();
    auto* pinned = cache.get(key(0), load);
    expect(pinned && *pinned == 0);
    for (size_t i = 100; i < 104; ++i) expect(cache.get(key(i), load) != nullptr);
    expect(cache.size() == cache.capacity);
    expect(*pinned == 0);
    expect(cache.get(key(0), load) == pinned);
    expect(cache.get(key(1), load) == nullptr); // evicted, budget spent
    cache.begin_frame();
    int failures = 0;
    auto fail = [&](const auto&) {++failures;return -1; };
    expect(*cache.get("missing", fail) == -1);
    cache.begin_frame();
    expect(*cache.get("missing", fail) == -1 && failures == 1);
    cache.invalidate("missing");
    expect(*cache.get("missing", fail) == -1 && failures == 1);
    cache.begin_frame();
    expect(*cache.get("missing", fail) == -1 && failures == 2);
    cache.clear();
    expect(cache.size() == 0);
    cache.begin_frame();
    expect(cache.attempted() == 0);
    // Background generation can publish a thumbnail after a negative cache
    // entry was already drawn. Invalidate before the next frame, not during it.
    {
        g::Cache<int> generated;
        generated.begin_frame();
        int pixels = -1;
        auto loader = [&](const auto&) { return pixels; };
        expect(*generated.get("generated", loader) == -1);
        pixels = 7;
        generated.invalidate("generated");
        expect(*generated.get("generated", loader) == -1);
        generated.begin_frame();
        expect(*generated.get("generated", loader) == 7);
    }
    // WRL ComPtr overloads operator& with a proxy whose conversion releases the
    // interface. Cache::get must not take the address that way.
    struct Poisoned {
        int* held;
        Poisoned(int* h = nullptr) : held(h) {}
        struct Proxy {
            Poisoned* owner;
            operator const Poisoned*() const {
                owner->held = nullptr;
                return owner;
            }
        };
        Proxy operator&() { return Proxy{this}; }
    };
    {
        g::Cache<Poisoned> poisoned;
        poisoned.begin_frame();
        int payload = 7;
        int calls = 0;
        auto load = [&](const auto&) {++calls;return Poisoned(&payload); };
        const Poisoned* firstCall = poisoned.get("key", load);
        expect(firstCall && firstCall->held == &payload);
        const Poisoned* secondCall = poisoned.get("key", load);
        expect(secondCall && secondCall->held == &payload);
        expect(calls == 1);
    }
    std::cout << "PASS: " << checks << " gallery assertions\n";
}

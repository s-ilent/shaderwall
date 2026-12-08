#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "personalization_win.h"
#else
#include "personalization_toml.h"
#endif
#include <cstdlib>
#include <iostream>
#include <fstream>

namespace {
unsigned passed = 0;
void test(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAILED assertion " << passed + 1 << ": " << what << '\n';
        std::abort();
    }
    ++passed;
}
template <class F>
void rejects(F f, const char* what) {
    bool failed = false;
    try {
        f();
    } catch (const std::runtime_error&) {
        failed = true;
    }
    test(failed, what);
}
struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};
}

int main(int argc, char** argv) {
    using namespace swpersonal;
    using namespace swparam;
    const Overrides values{{"speed", .5f}, {"count", int32_t(7)}, {"enabled", true}, {"tint", Color{.1f, .2f, .3f}}, {"mode", std::string("B")}};
    const UserPreset preset{"{abcd0000-0000-0000-0000-000000000001}", "bundled:missing", {"User \"preset\"", values}};
    const UserPreset external{"{abcd0000-0000-0000-0000-000000000002}", R"(file:C:\Shaders\a.hlsl)", {"Night", values}};
    const Store original{{preset, external}};
    const auto bytes = serialize(original);
    const auto decoded = parse(bytes);
    test(decoded.presets.size() == 2, "record counts");
    const auto& p = decoded.presets.front();
    const auto& i = decoded.presets[1];
    test(p.id == preset.id && p.wallpaper == preset.wallpaper && p.preset.label == preset.preset.label, "preset identity and name round trip");
    test(same_overrides(p.preset.values, values), "all typed values including explicit defaults round trip");
    test(i.id == external.id && i.wallpaper == external.wallpaper && i.preset.label == external.preset.label, "external preset identity and locator round trip");
    test(same_overrides(i.preset.values, values), "external preset values round trip");
    test(serialize(decoded) == bytes, "deterministic serialization");
    test(parse(serialize({})).presets.empty(), "empty store round trip");
    test(parse(serialize(Store{{{external.id, "bundled:plain", {"Empty", {}}}}})).presets[0].preset.values.empty(), "empty preset values round trip");
    rejects([] { (void)parse("version = 2\n"); }, "reject unknown version");
    rejects([] { (void)parse("version = 1\ninstances = []\n"); }, "reject superseded instance schema without discarding data");
    rejects([] { (void)parse("version = 1\nextra = true\n"); }, "reject unknown key");
    rejects([] { (void)parse("version = 1\npresets = 42\n"); }, "reject invalid array");
    rejects([] { (void)parse("version = 1\n[[presets]]\nlabel = 'missing fields'\n"); }, "reject missing fields");
    rejects([] { (void)parse("version = 1\npresets = [3]\n"); }, "reject non-table entry");
    rejects([] { (void)parse(std::string(maxBytes + 1, ' ')); }, "reject oversized file");
    rejects([&] { (void)serialize(Store{{preset, preset}}); }, "reject duplicate record IDs before writing");
    test(load(std::nullopt).presets.empty(), "absent store is new preset store");
    rejects([] { (void)load(std::string("invalid")); }, "invalid store is not an empty preset store");
    if (argc != 2) throw std::runtime_error("Supply a unique scratch file path");
    const std::filesystem::path path = argv[1];
    if (snapshot(path)) throw std::runtime_error("Scratch file already exists");
    Cleanup cleanup{path};
    test(!snapshot(path), "absent snapshot");
    unsigned writes = 0;
    // Inject a test writer; the application supplies atomic_save_bytes.
    const auto write = [&](const auto& dest, const std::string& data) {
        ++writes;
        std::ofstream f(dest, std::ios::binary | std::ios::trunc);
        f << data;
        f.close();
        if (!f) throw std::runtime_error("Scratch write failed");
    };
    const auto committed = save(path, original, std::nullopt, write);
    test(snapshot(path) == committed && writes == 1, "save publishes validated bytes");
    rejects([&] { (void)save(path, {}, std::nullopt, write); }, "stale writer rejected");
    test(snapshot(path) == committed && writes == 1, "stale writer leaves committed bytes");
    rejects([&] { (void)save(path, Store{{preset, preset}}, committed, write); }, "invalid candidate rejected before writer");
    test(writes == 1 && snapshot(path) == committed, "invalid candidate leaves store unchanged");
    auto next = decoded;
    next.presets[1].preset.label = "Evening";
    rejects([&] { (void)save(path, next, committed, [](const auto&, const auto&) { throw std::runtime_error("Injected failure"); }); }, "writer failure propagates");
    test(snapshot(path) == committed, "failed writer does not report committed change");
    const auto updated = save(path, next, committed, write);
    test(load(snapshot(path)).presets[1].preset.label == "Evening" && updated != committed, "explicit update persists");
    write(path, "corrupt");
    const auto rejected = snapshot(path);
    rejects([&] { (void)save(path, {}, rejected, write); }, "rejected store cannot be silently overwritten");
    test(snapshot(path) == rejected, "corrupt store preserved");
#ifdef _WIN32
    auto native = path;
    native += L".native";
    auto lock = native;
    lock += L".lock";
    if (snapshot(native) || std::filesystem::exists(lock)) throw std::runtime_error("Native scratch files already exist");
    Cleanup nativeCleanup{native}, lockCleanup{lock};
    {
        StoreWriteLease lease(native);
        rejects([&] { (void)save_atomic(native, original, std::nullopt); }, "exclusive lease rejects competing writer");
        test(!snapshot(native), "busy writer cannot publish");
    }
    const auto nativeBytes = save_atomic(native, original, std::nullopt);
    test(snapshot(native) == nativeBytes, "native atomic write publishes valid store");
    rejects([&] { (void)save_atomic(native, {}, std::nullopt); }, "native stale writer rejected");
    test(snapshot(native) == nativeBytes, "native stale writer preserves bytes");
    const auto newBytes = save_atomic(native, next, nativeBytes);
    test(snapshot(native) == newBytes && load(snapshot(native)).presets[1].preset.label == "Evening", "native replacement succeeds after lease release");
#endif
    std::cout << "PASS: " << passed << " personalization TOML assertions\n";
}

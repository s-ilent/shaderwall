#include "package.h"
#include "utf8_path.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
namespace fs = std::filesystem;
static unsigned checks = 0;
static void expect(bool ok) {
    if (!ok) throw std::runtime_error("SWP8 assertion " + std::to_string(checks + 1));
    ++checks;
}
template <class F>
static void rejects(F f) {
    bool rejected = false;
    try {
        f();
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected);
}
static std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read fixture");
    return {std::istreambuf_iterator<char>(f), {}};
}
static std::string fixture(const fs::path& p) {
    auto bytes = read(p);
    for (size_t i = 0; (i = bytes.find("\r\n", i)) != std::string::npos;) bytes.erase(i, 1);
    return bytes;
}
static void u32(std::string& s, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) s += char((v >> (8 * i)) & 255u);
}
static std::string legacy() {
    std::string s = "SWP7";
    for (auto v : {0u, 1u, 0u, 4u, 1000u, 0u, 0u, 0u}) u32(s, v);
    for (unsigned i = 0; i < 16; ++i) u32(s, 0);
    u32(s, 32);
    s += "DXBC" + std::string(28, '\0');
    return s;
}
static std::string package(const std::string& wire) {
    auto old = legacy();
    auto s = "SWP8" + old.substr(4, 12);
    u32(s, static_cast<uint32_t>(wire.size()));
    return s + wire + old.substr(16);
}
int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--parse-wire") {
            try {
                (void)swp::metadata_schema(read(fs::path(swutf8::widen(argv[2]))));
            } catch (const std::runtime_error&) {
                return 2;
            }
            return 0;
        }
        if (argc == 4 && std::string(argv[1]) == "--dump-slots") {
            auto schema = swp::metadata_schema(read(fs::path(swutf8::widen(argv[2]))));
            swparam::Overrides values;
            const std::string preset = argv[3];
            if (preset != "-") {
                bool found = false;
                for (const auto& p : schema.presets)
                    if (p.label == preset) {
                        values = p.values;
                        found = true;
                        break;
                    }
                if (!found) return 2;
            }
            for (const auto& slot : swparam::pack_overrides(schema, values))
                for (auto word : slot.words) std::cout << word << '\n';
            return 0;
        }
        if (argc != 2) return 1;
        const auto root = fs::path(swutf8::widen(argv[1]));
        auto wire = fixture(root / "all-types.fixture");
        auto old = swp::parse(legacy());
        expect(old.schema.empty() && old.passes.size() == 1 && old.passes[0].id == 4 && !old.hdr);
        auto bytes = package(wire);
        rejects([&] { (void)swp::parse(bytes, false); }); // explicit legacy-only policy
        auto p = swp::parse(bytes);
        expect(p.passes[0].code == old.passes[0].code && p.assets.empty());
        expect(p.schema.parameters.size() == 5 && p.schema.presets.size() == 2 && p.schema.cursor);
        expect(p.schema.parameters[0].key == "gain" && std::get<float>(p.schema.parameters[0].initial) == .25f);
        expect(std::get<int32_t>(p.schema.parameters[1].initial) == -2);
        expect(std::get<bool>(p.schema.parameters[2].initial));
        expect(p.schema.parameters[3].options.size() == 2 && std::get<int32_t>(p.schema.parameters[3].initial) == 1);
        expect(std::get<swparam::Color>(p.schema.parameters[4].initial)[1] == .5f);
        auto slots = swparam::pack_overrides(p.schema, p.schema.presets[0].values);
        expect(slots[0].words[0] == swparam::bits(.75f) && slots[1].words[0] == 4 && slots[2].words[0] == 0 && slots[3].words[0] == 0);
        expect(slots[4].words[0] == 0 && slots[4].words[2] == swparam::bits(1.f));
        expect(p.schema.presets[1].values.empty());
        expect(swp::parse(package(fixture(root / "cursor-only.fixture")), true).schema.cursor);
        expect(swp::parse(package(fixture(root / "labels.fixture")), true).schema.presets.size() == 1);
        // Every truncated prefix must be rejected, not just the metadata header.
        for (size_t n = 0; n < bytes.size(); ++n) rejects([&] { (void)swp::parse(bytes.substr(0, n), true); });
        rejects([&] { (void)swp::parse(bytes + "x", true); });
        rejects([&] { (void)swp::parse("SWP9" + bytes.substr(4), true); });
        for (const auto& bad : std::vector<std::string>{"", "// @shaderwall cursor", "// @shaderwall hdr\n", "// @shaderwall cursor\n// @shaderwall cursor\n", "// @shaderwall cursor\ncode\n", "// @shaderwall param float x nan 0 1 \"X\"\n", "// @shaderwall cursor\r\n", std::string(4097, 'x')})
            rejects([&] { (void)swp::parse(package(bad), true); });
        auto invalidSize = bytes;
        for (size_t i = 16; i < 20; ++i) invalidSize[i] = char(255);
        rejects([&] { (void)swp::parse(invalidSize, true); });
        std::cout << checks << " package metadata assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

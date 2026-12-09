#include "verify_shader_cache.h"
#include "verify_shader_sha.h"
#include <iostream>
#include <thread>
#include <atomic>
using namespace swverify;
void expect(bool value, const char* why) { if (!value) throw std::runtime_error(why); }
int main() {
    try {
        expect(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA known vector");
        const auto root = fs::temp_directory_path() / ("sw-cache-test-" + std::to_string(std::random_device{}()));
        expect(fs::create_directory(root), "temp path collision");
        struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); } } cleanup{root};
        Cache a{root, "compiler-v1", sha256};
        unsigned compiles = 0;
        auto valid = [](std::string_view b) { return b.starts_with("bytecode:"); };
        auto compile = [&] { ++compiles; return std::string("bytecode:good"); };
        auto run = [&](Cache& c, std::string_view options, std::string_view source) { return c.get(options, source, valid, compile); };
        expect(run(a, "ps_5_0", "wrapped") == "bytecode:good" && compiles == 1, "cold compile");
        Cache b{root, "compiler-v1", sha256};
        expect(run(b, "ps_5_0", "wrapped") == "bytecode:good" && compiles == 1 && b.hits == 1, "persistent hit");
        run(b, "ps_5_0", "wrapped2"); run(b, "ps_6_0", "wrapped");
        Cache newer{root, "compiler-v2", sha256}; run(newer, "ps_5_0", "wrapped");
        expect(compiles == 4, "source/options/toolchain invalidation");
        const auto dest = a.path(identity(a.toolchain, "ps_5_0", "wrapped"));
        auto raw = read_record(dest); raw.back() ^= 1;
        { std::ofstream out(dest, std::ios::binary | std::ios::trunc); out.write(raw.data(), raw.size()); }
        run(a, "ps_5_0", "wrapped"); expect(compiles == 5, "same-length corruption not detected");
        run(a, "ps_5_0", "wrapped"); expect(compiles == 5, "corrupt record was not repaired");
        for (int i = 0; i < 2; ++i) {
            bool failed = false;
            try { a.get("ps_5_0", "invalid", valid, []() -> std::string { throw std::runtime_error("compile failed"); }); }
            catch (const std::runtime_error&) { failed = true; }
            expect(failed && !fs::exists(a.path(identity(a.toolchain, "ps_5_0", "invalid"))), "failure cached");
        }
        Cache disabled{{}, "compiler-v1", sha256}; run(disabled, "ps_5_0", "wrapped"); expect(compiles == 6, "cold bypass");
        // Real concurrent writers can only publish complete records. Both may
        // compile on a cold miss; neither may destroy the other's output.
        std::atomic<unsigned> errors{0};
        auto worker = [&] { try { Cache c{root, "compiler-v1", sha256}; for (int i = 0; i < 20; ++i) expect(c.get("ps_6_0", "shared", valid, [] { return std::string("bytecode:shared"); }) == "bytecode:shared", "concurrent value"); } catch (...) { ++errors; } };
        std::thread one(worker), two(worker); one.join(); two.join(); expect(errors == 0, "concurrent publication");
        Cache after{root, "compiler-v1", sha256}; expect(after.get("ps_6_0", "shared", valid, []() -> std::string { throw std::runtime_error("unexpected miss"); }) == "bytecode:shared", "published record unusable");
        std::cout << "PASS: shader cache persistence, source/options/compiler identity, integrity, failure, cold bypass, concurrent publication\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

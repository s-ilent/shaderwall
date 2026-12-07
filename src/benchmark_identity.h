#pragma once
// Benchmark-only evidence. No files or retained bytecode in the normal renderer.
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <stdexcept>
#include <utility>
#include <iterator>
namespace swbench {
inline thread_local const std::filesystem::path* active = nullptr;
struct Scope {
    std::filesystem::path directory;
    const std::filesystem::path* previous;
    explicit Scope(std::filesystem::path path, bool enabled = true) : directory(std::move(path)), previous(active) {
        if (!enabled) return;
        if (!std::filesystem::create_directory(directory)) throw std::runtime_error("Benchmark identity directory already exists");
        active = &directory;
    }
    ~Scope() { active = previous; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
inline void record(const std::string& name, std::string_view bytes) {
    if (!active) return;
    auto file = *active / name;
    // The same artifact can be reached from more than one construction path. Recording the same
    // bytes twice is not a mismatch; only differing bytes for one name are.
    if (std::filesystem::exists(file)) {
        std::ifstream previous(file, std::ios::binary);
        std::string seen((std::istreambuf_iterator<char>(previous)), {});
        if (seen == std::string(bytes)) return;
        throw std::runtime_error("Conflicting benchmark identity artifact: " + name);
    }
    std::ofstream out(file, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("Benchmark identity write failed: " + name);
}
inline void vertex(const void* bytes, size_t size) {
    if (active) record("vertex.bin", {static_cast<const char*>(bytes), size});
}
inline void pixel(std::string_view bytes) {
    if (active) record("pass-4.bin", bytes);
}
// Compiled bytecode alone cannot name the source that produced each pass, so the parsed source
// bodies are recorded under the names the comparison tool pairs with pass-N.bin.
template <class Source>
void graph_source(const Source& src) {
    if (!active) return;
    for (const auto& p : src.passes) record("wrapped-" + std::to_string(p.id) + ".hlsl", p.body);
}
template <class Package>
void graph(const Package& package) {
    if (!active) return;
    // Capture the actual compiled pass objects, not just the original SWG text.
    for (const auto& p : package.passes) record("pass-" + std::to_string(p.id) + ".bin", p.code);
    // Asset data is captured too, to detect a cache or translation mismatch.
    for (size_t i = 0; i < package.assets.size(); ++i) {
        const auto& a = package.assets[i];
        record("asset-" + std::to_string(i) + "-flags.txt", std::to_string(a.kind) + ":" + std::to_string(a.flags));
        for (size_t j = 0; j < a.faces.size(); ++j) record("asset-" + std::to_string(i) + "-" + std::to_string(j) + ".bin", a.faces[j]);
    }
    std::string topology = std::to_string(package.hdr) + "\n";
    for (const auto& p : package.passes) {
        topology += std::to_string(p.id) + ":" + std::to_string(p.scale) + ":" + std::to_string(static_cast<unsigned>(p.format)) + ":" + std::to_string(p.width) + ":" + std::to_string(p.height) + "\n";
        for (const auto& c : p.channels) topology += std::to_string(c.kind) + ":" + std::to_string(c.index) + ":" + std::to_string(c.filter) + ":" + std::to_string(c.wrap) + "\n";
    }
    record("topology.txt", topology);
}
}

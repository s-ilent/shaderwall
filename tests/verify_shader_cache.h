#pragma once
// Verification-only content-addressed shader bytecode store. No runtime result
// is cached. A digest selects a record; the full identity and payload digest
// are checked again before bytecode may be installed in a real renderer.
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace swverify {
namespace fs = std::filesystem;
using Digest = std::function<std::string(std::string_view)>;
inline constexpr size_t maxRecord = 48u * 1024u * 1024u;
inline constexpr size_t maxBytecode = 8u * 1024u * 1024u;
inline void append_field(std::string& out, std::string_view field) {
    const auto n = static_cast<uint64_t>(field.size());
    for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>(n >> (8 * i)));
    out.append(field);
}
inline bool field(std::string_view& remaining, std::string_view& out) {
    if (remaining.size() < 8) return false;
    uint64_t n = 0;
    for (unsigned i = 0; i < 8; ++i) n |= uint64_t(static_cast<unsigned char>(remaining[i])) << (8 * i);
    remaining.remove_prefix(8);
    if (n > remaining.size()) return false;
    out = remaining.substr(0, static_cast<size_t>(n));
    remaining.remove_prefix(static_cast<size_t>(n));
    return true;
}
inline std::string identity(std::string_view toolchain, std::string_view options, std::string_view wrapped) {
    std::string key = "SW-verify-shader-v1";
    append_field(key, toolchain);
    append_field(key, options);
    append_field(key, wrapped);
    return key;
}
inline std::string read_record(const fs::path& path) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > maxRecord || !fs::is_regular_file(path, ec) || ec) return {};
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string bytes(static_cast<size_t>(size), '\0');
    if (!in.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) || in.peek() != std::char_traits<char>::eof()) return {};
    return bytes;
}
inline bool publish(const fs::path& dest, std::string_view bytes) {
    // Reserve an exclusive temporary directory. Never share a fixed .tmp or
    // remove a competitor's valid entry to make a rename succeed.
    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);
    if (ec) return false;
    std::random_device random;
    fs::path temp;
    for (unsigned i = 0; i < 16; ++i) {
        auto candidate = dest.parent_path() / (".write-" + std::to_string(random()) + "-" + std::to_string(random()));
        if (fs::create_directory(candidate, ec)) { temp = std::move(candidate); break; }
        ec.clear();
    }
    if (temp.empty()) return false;
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code e; fs::remove_all(path, e); } } cleanup{temp};
    const auto file = temp / "record";
    { std::ofstream out(file, std::ios::binary); out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); out.close(); if (!out) return false; }
    fs::rename(file, dest, ec);
    return !ec;
}
struct Cache {
    fs::path root;
    std::string toolchain;
    Digest sha;
    size_t hits = 0, misses = 0;
    bool enabled() const { return !root.empty() && !toolchain.empty(); }
    fs::path path(std::string_view key) const { return root / (sha(key) + ".swbc"); }
    template <class Validate, class Compile>
    std::string get(std::string_view options, std::string_view wrapped, Validate validate, Compile compile) {
        const auto key = identity(toolchain, options, wrapped);
        if (enabled()) {
            const auto raw = read_record(path(key));
            std::string_view rem(raw), stored, checksum, code;
            if (field(rem, stored) && field(rem, checksum) && field(rem, code) && rem.empty() &&
                stored == key && !code.empty() && code.size() <= maxBytecode && checksum == sha(code)) {
                // Compiler validation of cached DXIL can fail; a miss is safe.
                bool valid = false;
                try { valid = validate(code); } catch (const std::exception&) {}
                if (valid) { ++hits; return std::string(code); }
            }
        }
        ++misses;
        auto code = compile(); // a throw never publishes a success
        if (code.empty() || code.size() > maxBytecode || !validate(code)) throw std::runtime_error("Invalid compiled shader bytecode");
        if (enabled()) {
            std::string raw;
            append_field(raw, key);
            append_field(raw, sha(code));
            append_field(raw, code);
            if (raw.size() <= maxRecord) {
                try { (void)publish(path(key), raw); } catch (const std::exception&) {} // cache I/O is optional
            }
        }
        return code;
    }
};
} // namespace swverify

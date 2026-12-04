#pragma once
// Bounded binary reads shared by profiles, library assets and shader loading.
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
namespace swfile {
// Optional affordances should fail closed on inaccessible paths. Strict
// validation and loading still report errors to the caller.
inline bool regular_file(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec;
}
inline std::string read(const std::filesystem::path& path, size_t limit, const char* label) {
    // Check the size before allocating; read one additional byte to detect growth.
    // Regular-file checks preserve the caller's symlink policy (library is stricter).
    if (!regular_file(path)) throw std::runtime_error(std::string("Cannot open ") + label);
    std::error_code ec;
    const auto n = std::filesystem::file_size(path, ec);
    if (ec) throw std::runtime_error(std::string("Cannot inspect ") + label);
    if (n > limit || n >= static_cast<std::uintmax_t>((std::numeric_limits<std::streamsize>::max)()) || n >= (std::string{}.max_size()))
        throw std::runtime_error(std::string(label) + " exceeds size limit");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("Cannot open ") + label);
    std::string bytes(static_cast<size_t>(n) + 1, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (in.bad() || !in.eof() || static_cast<std::uintmax_t>(in.gcount()) != n)
        throw std::runtime_error(std::string("Cannot read ") + label + " (file may have changed)");
    bytes.resize(static_cast<size_t>(n));
    return bytes;
}
}

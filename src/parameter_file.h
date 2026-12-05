#pragma once
#include "authored_color.h"
#include "file_io.h"
namespace swparam {
inline Schema file_schema(const std::filesystem::path& path) {
    auto ext = path.extension().u8string();
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (ext != ".hlsl") return {};
    return swcolor::authored_metadata(swfile::read(path, 8u * 1024u * 1024u, "shader metadata")).schema;
}
inline void validate_file_overrides(const std::filesystem::path& path, const Overrides& values) {
    if (!values.empty()) (void)pack_overrides(file_schema(path), values);
}
}

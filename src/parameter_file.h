#pragma once
#include "authored_color.h"
#include "file_io.h"
#include "package.h"
#include "graph_source.h"
#include "shader_formats.h"
#include "utf8_path.h"
namespace swparam {
inline Schema file_schema(const std::filesystem::path& path) {
    auto ext = swutf8::path(path.extension());
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    const auto* format = swformat::find(ext);
    if (!format) return {};
    // A graph source declares its parameters above its passes, so its schema is
    // read from the source rather than from a compiled header.
    if (format->kind == swformat::Kind::Graph) {
        if (!swfile::regular_file(path)) throw std::runtime_error("Missing graph source");
        return swg::parse_source(swfile::read(path, 8u * 1024u * 1024u, "graph source")).schema;
    }
    if (format->kind != swformat::Kind::Hlsl) return {};
    return swcolor::authored_metadata(swfile::read(path, 8u * 1024u * 1024u, "shader metadata")).schema;
}
inline void validate_file_overrides(const std::filesystem::path& path, const Overrides& values) {
    if (!values.empty()) (void)pack_overrides(file_schema(path), values);
}
}

#pragma once
#include "shader_parameters.h"
namespace swp {
// SWP8 carries only canonical header declarations, never executable source.
inline swparam::Schema metadata_schema(const std::string& bytes) {
    if (bytes.empty() || bytes.size() > swparam::maxMetadataBytes || bytes.back() != '\n') throw std::runtime_error("Invalid SWP8 metadata size or termination");
    swparam::Schema schema;
    const std::string prefix = "// @shaderwall ";
    size_t pos = 0;
    while (pos < bytes.size()) {
        const auto end = bytes.find('\n', pos);
        if (bytes.compare(pos, prefix.size(), prefix) != 0) throw std::runtime_error("Invalid SWP8 metadata declaration");
        const auto start = pos + prefix.size();
        if (start >= end) throw std::runtime_error("Empty SWP8 declaration");
        const auto split = bytes.find(' ', start);
        const auto stop = split < end ? split : end;
        const auto name = bytes.substr(start, stop - start);
        if (name != "param" && name != "preset" && name != "cursor") throw std::runtime_error("Unsupported SWP8 metadata declaration");
        const auto rest = bytes.substr(stop, end - stop);
        // Wire format uses LF only; labels still use the native UTF-8/escape parser.
        if (rest.find('\r') != std::string::npos || rest.find('\0') != std::string::npos) throw std::runtime_error("Invalid SWP8 metadata character");
        swparam::declaration(schema, name, rest);
        pos = end + 1;
    }
    if (schema.empty()) throw std::runtime_error("Empty SWP8 schema");
    return schema;
}
}

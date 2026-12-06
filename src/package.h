#pragma once
// Portable little-endian SWP7 package parser. No Windows dependencies.
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include "package_metadata.h"
namespace swp {
constexpr uint32_t MaxPackage = 256u * 1024u * 1024u, MaxFace = 32u * 1024u * 1024u, MaxCode = 8u * 1024u * 1024u;
struct Channel {
    uint32_t kind = 0, index = 0, filter = 0, wrap = 0;
}; // 0 absent, 1 buffer, 2 image, 3 cube; filter 0 nearest 1 linear 2 mipmap
struct Asset {
    uint32_t kind = 0, flags = 0;
    std::vector<std::string> faces;
};
// Stable wire IDs, not DXGI enum values. Formats describe numeric storage, not colour.
enum class Format : uint32_t { RGBA32F,
    R8,
    R16F,
    RG8,
    R32F,
    RG16F,
    RGBA8,
    RGB10A2,
    R11G11B10F,
    RG32F,
    RGBA16F };
inline constexpr uint32_t bytes_per_pixel(Format f) {
    switch (f) {
    case Format::RGBA32F: return 16;
    case Format::R8: return 1;
    case Format::R16F:
    case Format::RG8: return 2;
    case Format::R32F:
    case Format::RG16F:
    case Format::RGBA8:
    case Format::RGB10A2:
    case Format::R11G11B10F: return 4;
    case Format::RG32F:
    case Format::RGBA16F: return 8;
    }
    return 0;
}
struct Pass {
    uint32_t id = 0, scale = 1000;
    Format format = Format::RGBA32F;
    uint32_t width = 0, height = 0;
    std::array<Channel, 4> channels{};
    std::string code;
};
inline uint32_t extent(uint32_t base, uint32_t scale, uint32_t fixed) {
    return fixed ? fixed : std::max(1u, static_cast<uint32_t>((uint64_t(base) * scale + 500) / 1000));
}
struct Package {
    std::vector<Asset> assets;
    std::vector<Pass> passes;
    bool hdr = false; // authored linear HDR; independent of target presentation
    swparam::Schema schema;
};
struct Reader {
    const std::string& bytes;
    size_t pos = 0;
    void need(size_t n) {
        if (n > bytes.size() - pos) throw std::runtime_error("Truncated SWP package");
    }
    uint32_t u32() {
        need(4);
        uint32_t n = 0;
        for (unsigned i = 0; i < 4; ++i) n |= uint32_t(static_cast<unsigned char>(bytes[pos++])) << (8 * i);
        return n;
    }
    std::string blob(uint32_t limit) {
        auto n = u32();
        if (!n || n > limit) throw std::runtime_error("Invalid SWP blob size");
        need(n);
        auto b = bytes.substr(pos, n);
        pos += n;
        return b;
    }
};
// Metadata is validated here; reflected shader bindings are validated before execution.
inline Package parse(const std::string& bytes, bool allowMetadata = true) {
    const bool metadata = bytes.compare(0, 4, "SWP8") == 0;
    if (bytes.size() < 16 || bytes.size() > MaxPackage || (bytes.compare(0, 4, "SWP7") && !metadata)) throw std::runtime_error("Expected SWP7 or SWP8 package; recompile older packages from source");
    if (metadata && !allowMetadata) throw std::runtime_error("SWP8 metadata requires graph shader input support");
    Reader r{bytes, 4};
    auto ac = r.u32(), pc = r.u32(), flags = r.u32();
    if (flags > 1) throw std::runtime_error("Invalid SWP output flags");
    if (ac > 20 || pc < 1 || pc > 5) throw std::runtime_error("Invalid SWP asset/pass count");
    Package p;
    p.hdr = flags == 1;
    if (metadata) p.schema = metadata_schema(r.blob(static_cast<uint32_t>(swparam::maxMetadataBytes)));
    for (uint32_t i = 0; i < ac; ++i) {
        Asset a;
        a.kind = r.u32();
        a.flags = r.u32();
        if ((a.kind != 2 && a.kind != 3) || a.flags > 3) throw std::runtime_error("Invalid SWP asset");
        for (unsigned j = 0; j < (a.kind == 2 ? 1u : 6u); ++j) a.faces.push_back(r.blob(MaxFace));
        p.assets.push_back(std::move(a));
    }
    uint32_t previous = 0;
    std::array<bool, 5> found{};
    for (uint32_t i = 0; i < pc; ++i) {
        Pass q;
        q.id = r.u32();
        q.scale = r.u32();
        q.format = static_cast<Format>(r.u32());
        q.width = r.u32();
        q.height = r.u32();
        if (q.id > 4 || (i && q.id <= previous)) throw std::runtime_error("Invalid SWP pass order");
        if (!bytes_per_pixel(q.format) || q.scale < 100 || q.scale > 1000 || (q.width == 0) != (q.height == 0) || q.width > 16384 || q.height > 16384 || (q.width && q.scale != 1000)) throw std::runtime_error("Invalid SWP buffer resource");
        if (q.id == 4 && (q.scale != 1000 || q.format != Format::RGBA32F || q.width)) throw std::runtime_error("Image presentation resource is host-owned");
        previous = q.id;
        found[q.id] = true;
        for (auto& c : q.channels) {
            c.kind = r.u32();
            c.index = r.u32();
            c.filter = r.u32();
            c.wrap = r.u32();
            if (c.kind > 3 || c.filter > 2 || c.wrap > 1 || (!c.kind && (c.index || c.filter || c.wrap)) || (c.kind == 1 && c.index >= 4) || (c.kind >= 2 && (c.index >= p.assets.size() || p.assets[c.index].kind != c.kind))) throw std::runtime_error("Invalid SWP channel");
        }
        q.code = r.blob(MaxCode);
        if (q.code.size() < 32 || q.code.compare(0, 4, "DXBC")) throw std::runtime_error("SWP pass must contain DXBC");
        p.passes.push_back(std::move(q));
    }
    if (!found[4] || r.pos != bytes.size()) throw std::runtime_error("Missing Image or trailing SWP data");
    for (const auto& q : p.passes)
        for (const auto& c : q.channels)
            if (c.kind == 1 && !found[c.index]) throw std::runtime_error("Missing buffer dependency");
    return p;
}
inline void require_authored_mode(const Package& p, bool hdr) {
    if (p.hdr != hdr) throw std::runtime_error(p.hdr ? "Library metadata does not match authored HDR package" : "Library metadata does not match authored SDR package");
}
struct BufferPlan {
    bool used = false, history = false, mips = false;
};
inline std::array<BufferPlan, 4> plan(const Package& p) {
    std::array<BufferPlan, 4> result{};
    for (const auto& q : p.passes) {
        if (q.id < 4) result[q.id].used = true;
        for (const auto& c : q.channels)
            if (c.kind == 1) {
                auto& b = result[c.index];
                b.history |= c.index >= q.id;
                b.mips |= c.filter == 2;
            }
    }
    return result;
}
// Read current output from earlier passes; previous frame from self/later passes.
inline unsigned read_index(unsigned writeIndex, bool history, uint32_t producer, uint32_t consumer) { return history && producer >= consumer ? 1u - writeIndex : writeIndex; }
inline const char* name(uint32_t id) {
    static constexpr const char* names[] = {"A", "B", "C", "D", "Image"};
    return names[id];
}
}

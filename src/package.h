#pragma once
// Portable little-endian SWP1 package parser. No Windows dependencies.
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
namespace swp {
constexpr uint32_t MaxPackage = 256u * 1024u * 1024u, MaxFace = 32u * 1024u * 1024u, MaxCode = 8u * 1024u * 1024u;
struct Channel {
    uint32_t kind = 0, index = 0, filter = 0, wrap = 0;
}; // 0 absent, 1 buffer, 2 image, 3 cube; filter 0 nearest 1 linear 2 mipmap
struct Asset {
    uint32_t kind = 0, flags = 0;
    std::vector<std::string> faces;
};
struct Pass {
    uint32_t id = 0, scale = 1000;
    std::array<Channel, 4> channels{};
    std::string code;
};
struct Package {
    std::vector<Asset> assets;
    std::vector<Pass> passes;
    bool hdr = false;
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
inline Package parse(const std::string& bytes) {
    if (bytes.size() < 12 || bytes.size() > MaxPackage || (bytes.compare(0, 4, "SWP1") && bytes.compare(0, 4, "SWPH"))) throw std::runtime_error("Invalid SWP1/SWPH package");
    Reader r{bytes, 4};
    auto ac = r.u32(), pc = r.u32();
    if (ac > 20 || pc < 1 || pc > 5) throw std::runtime_error("Invalid SWP asset/pass count");
    Package p;
    p.hdr = bytes.compare(0, 4, "SWPH") == 0;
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
        if (q.id > 4 || (i && q.id <= previous) || q.scale < 100 || q.scale > 1000 || (q.id == 4 && q.scale != 1000)) throw std::runtime_error("Invalid SWP pass order/scale");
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
inline void require_mode(const Package& p, bool hdr) {
    if (p.hdr != hdr) throw std::runtime_error(p.hdr ? "HDR package requires --hdr" : "SDR package requires SDR output (omit --hdr)");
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

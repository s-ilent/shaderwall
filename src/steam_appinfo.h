#pragma once
#include "steam_policy.h"
#include <istream>
#include <atomic>
#include <map>
#include <set>
#include <limits>
namespace swsteam {
// Format reference: https://github.com/xPaw/SteamAppInfo (README, v39-42).
// Independent bounded parser; classification only, no account/token processing.
enum class AppType { Unknown,
    Other,
    Game };
using Types = std::map<uint32_t, AppType>;
inline AppType type_name(std::string_view s) { return eq(s, "game") || eq(s, "demo") ? AppType::Game : s.empty() ? AppType::Unknown
                                                                                                                 : AppType::Other; }
inline AppType type_flag(uint32_t n) { return n == 1 || n == 8 ? AppType::Game : n ? AppType::Other
                                                                                   : AppType::Unknown; }
inline unsigned shard_for(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h & 255u;
}
inline void merge_type(Types& out, uint32_t id, AppType t) {
    auto p = out.emplace(id, t);
    if (!p.second && p.first->second != t) p.first->second = AppType::Unknown;
}
namespace appinfo {
[[noreturn]] inline void bad() { throw std::runtime_error("Invalid or unsupported Steam appinfo"); }
struct Bytes {
    std::string_view s;
    size_t p = 0;
    size_t remaining() const { return s.size() - p; }
    std::string_view take(size_t n) {
        if (n > remaining()) bad();
        auto r = s.substr(p, n);
        p += n;
        return r;
    }
    uint32_t byte() { return static_cast<unsigned char>(take(1)[0]); }
    uint32_t u32() {
        uint32_t v = 0;
        for (unsigned i = 0; i < 4; ++i) v |= byte() << (i * 8);
        return v;
    }
    uint64_t u64() {
        uint64_t l = u32();
        return l | (uint64_t(u32()) << 32);
    }
    std::string_view str() {
        auto end = s.find('\0', p);
        if (end == std::string_view::npos || end - p > 1024u * 1024) bad();
        auto r = take(end - p);
        take(1);
        return r;
    }
};
inline uint32_t crc(std::string_view s) {
    uint32_t c = ~0u;
    for (unsigned char b : s) {
        c ^= b;
        for (unsigned i = 0; i < 8; ++i) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}
inline std::string read_at(std::istream& in, uint64_t pos, size_t n, uint64_t size) {
    if (pos > size || n > size - pos || n > 64u * 1024 * 1024) bad();
    std::string s(n, '\0');
    in.clear();
    in.seekg(static_cast<std::streamoff>(pos));
    if (!in || !in.read(s.data(), static_cast<std::streamsize>(n))) bad();
    return s;
}
inline uint64_t size_of(std::istream& in) {
    in.clear();
    in.seekg(0, std::ios::end);
    auto n = in.tellg();
    if (n < 0) bad();
    return static_cast<uint64_t>(n);
}
inline std::vector<std::string_view> strings(Bytes& b, uint32_t n) {
    if (n > 2000000 || n > b.remaining()) bad();
    std::vector<std::string_view> out;
    out.reserve(n);
    for (uint32_t i = 0; i < n; ++i) out.push_back(b.str());
    return out;
}
struct KV {
    Bytes b;
    const std::vector<std::string_view>* keys;
    size_t nodes = 0;
    std::string_view key() {
        if (!keys) return b.str();
        auto i = b.u32();
        if (i >= keys->size()) bad();
        return (*keys)[i];
    }
    std::vector<Node> list(unsigned depth = 0) {
        if (depth > 32) bad();
        std::vector<Node> out;
        for (;;) {
            auto t = b.byte();
            if (t == 8) return out;
            if (++nodes > 100000) bad();
            Node n;
            n.key = key();
            switch (t) {
            case 0:
                n.object = true;
                n.children = list(depth + 1);
                break;
            case 1: n.value = b.str(); break;
            case 2:
            case 3:
            case 4:
            case 6: b.take(4); break;
            case 7:
            case 10: b.take(8); break;
            default: bad();
            }
            out.push_back(std::move(n));
        }
    }
};
inline AppType kv_type(std::string_view s, const std::vector<std::string_view>* keys) {
    KV kv{{s}, keys};
    auto nodes = kv.list();
    if (kv.b.remaining()) bad();
    auto root = unique(nodes, "appinfo");
    if (!root || !root->object) return AppType::Unknown;
    auto common = unique(root->children, "common");
    if (!common || !common->object) return AppType::Unknown;
    auto type = unique(common->children, "type");
    return type && !type->object ? type_name(type->value) : AppType::Unknown;
}
// Legacy caches: seek over uninstalled records rather than copying the database.
inline Types legacy(std::istream& in, const std::set<uint32_t>& wanted, const std::atomic<bool>* stop = nullptr) {
    Types out;
    if (wanted.empty()) return out;
    auto size = size_of(in);
    auto header = read_at(in, 0, 8, size);
    Bytes h{header};
    auto magic = h.u32();
    if (h.u32() != 1 || magic < 0x07564427u || magic > 0x07564429u) bad();
    uint64_t pos = 8, end = size;
    std::string table;
    std::vector<std::string_view> keys;
    if (magic == 0x07564429u) {
        auto raw = read_at(in, 8, 8, size);
        end = Bytes{raw}.u64();
        pos = 16;
        if (end < pos || end > size) bad();
        table = read_at(in, end, static_cast<size_t>(size - end), size);
        Bytes t{table};
        keys = strings(t, t.u32());
        if (t.remaining()) bad();
    }
    bool footer = false;
    size_t records = 0;
    while (pos < end) {
        if (stop && stop->load(std::memory_order_relaxed)) return {};
        if (++records > 2000000) bad();
        auto raw = read_at(in, pos, 4, end);
        auto id = Bytes{raw}.u32();
        pos += 4;
        if (!id) {
            footer = true;
            break;
        }
        raw = read_at(in, pos, 4, end);
        auto n = Bytes{raw}.u32();
        pos += 4;
        const size_t fixed = magic >= 0x07564428u ? 60 : 40;
        if (n < fixed || n > end - pos) bad();
        if (wanted.count(id)) {
            AppType type = AppType::Unknown;
            if (n - fixed <= 4u * 1024 * 1024) {
                try {
                    auto record = read_at(in, pos, n, end);
                    Bytes r{record};
                    if (r.u32() == 2) {
                        r.take(fixed - 4);
                        type = kv_type(r.take(r.remaining()), magic == 0x07564429u ? &keys : nullptr);
                    }
                } catch (const std::runtime_error&) {
                }
            }
            merge_type(out, id, type);
        }
        pos += n;
    }
    if (!footer || pos != end) bad();
    return out;
}
// v42: read the checked index and string table only, never the binary data section.
inline Types shard(std::istream& in, unsigned expected, const std::set<uint32_t>& wanted, const std::atomic<bool>* stop = nullptr) {
    Types out;
    auto size = size_of(in);
    auto raw = read_at(in, 0, 44, size);
    Bytes h{raw};
    if (h.u32() != 0x0756442au || h.u32() != 1 || h.u32() != expected || h.u32() != 256) bad();
    auto count = h.u32(), index = h.u32(), nstrings = h.u32(), table = h.u32(), data = h.u32(), indexcrc = h.u32(), headercrc = h.u32();
    if (uint64_t(44) + index + table + data != size || count > 2000000 || uint64_t(count) * 57 > index || nstrings > table || crc(std::string_view(raw).substr(0, 40)) != headercrc) bad();
    auto prefix = read_at(in, 44, size_t(index) + table, size);
    if (crc(prefix) != indexcrc) bad();
    Bytes b{std::string_view(prefix).substr(0, index)};
    std::set<uint32_t> seen;
    for (uint32_t i = 0; i < count; ++i) {
        if (stop && stop->load(std::memory_order_relaxed)) return {};
        auto id = b.u32(), offset = b.u32(), length = b.u32(), summary = b.u32();
        if (!id || shard_for(id) != expected || !seen.insert(id).second || offset > data || length > data - offset || length < 20 || summary < 41) bad();
        Bytes s{b.take(summary)};
        s.take(16);
        auto pre = s.byte();
        s.take(20);
        auto type = s.u32();
        if (wanted.count(id)) merge_type(out, id, pre ? AppType::Unknown : type_flag(type));
    }
    if (b.remaining()) bad();
    return out;
}
}
}

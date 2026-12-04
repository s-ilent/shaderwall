#pragma once
#include "steam_appinfo.h"
#include <sstream>
namespace steam_fixture {
inline void put(std::string& s, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) s += static_cast<char>(x >> (i * 8));
}
inline void put64(std::string& s, uint64_t x) {
    put(s, static_cast<uint32_t>(x));
    put(s, static_cast<uint32_t>(x >> 32));
}
inline void z(std::string& s, std::string_view v) {
    s += v;
    s += '\0';
}
inline std::string legacy(unsigned version, const std::vector<std::pair<uint32_t, std::string>>& items) {
    std::string records;
    for (auto& item : items) {
        std::string kv;
        auto key = [&](unsigned i, const char* name) {if(version==41)put(kv,i);else z(kv,name); };
        kv += '\0';
        key(0, "appinfo");
        kv += '\0';
        key(1, "common");
        kv += '\1';
        key(2, "type");
        z(kv, item.second);
        kv.append(3, '\10');
        put(records, item.first);
        unsigned fixed = version >= 40 ? 60 : 40;
        put(records, fixed + static_cast<uint32_t>(kv.size()));
        put(records, 2);
        records.append(fixed - 4, '\0');
        records += kv;
    }
    put(records, 0);
    std::string s;
    put(s, 0x07564400u + version);
    put(s, 1);
    if (version == 41) put64(s, 16 + records.size());
    s += records;
    if (version == 41) {
        put(s, 3);
        z(s, "appinfo");
        z(s, "common");
        z(s, "type");
    }
    return s;
}
inline std::string shard(uint32_t id, uint32_t type, bool pre = false) {
    std::string index, header, data(21, '\0');
    put(index, id);
    put(index, 0);
    put(index, static_cast<uint32_t>(data.size()));
    put(index, 41);
    index.append(16, '\0');
    index += char(pre);
    index.append(20, '\0');
    put(index, type);
    put(header, 0x0756442a);
    put(header, 1);
    put(header, swsteam::shard_for(id));
    put(header, 256);
    put(header, 1);
    put(header, static_cast<uint32_t>(index.size()));
    put(header, 0);
    put(header, 0);
    put(header, static_cast<uint32_t>(data.size()));
    put(header, swsteam::appinfo::crc(index));
    put(header, swsteam::appinfo::crc(header));
    return header + index + data;
}
}

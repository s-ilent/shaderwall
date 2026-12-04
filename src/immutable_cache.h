#pragma once
#include <map>
#include <memory>
#include <string>
#include <cstddef>
namespace swimmutable {
// Device-local, exact-byte keys. Weak values never pin unused GPU resources.
// Bound retained key memory and entry count; oversized entries bypass sharing.
template <class T>
class Cache {
    std::map<std::string, std::weak_ptr<T>> entries;
    size_t bytes = 0, hits = 0;
    size_t maxBytes, maxEntries;

  public:
    explicit Cache(size_t byteLimit = 32u * 1024 * 1024, size_t entryLimit = 256) : maxBytes(byteLimit), maxEntries(entryLimit) {}
    void prune() {
        for (auto i = entries.begin(); i != entries.end();) {
            if (i->second.expired()) {
                bytes -= i->first.size();
                i = entries.erase(i);
            } else
                ++i;
        }
    }
    template <class Load>
    std::shared_ptr<T> get(std::string key, Load load) {
        prune();
        auto i = entries.find(key);
        if (i != entries.end()) {
            if (auto v = i->second.lock()) {
                ++hits;
                return v;
            }
        }
        auto result = std::make_shared<T>(load());
        if (entries.size() < maxEntries && key.size() <= maxBytes - bytes) {
            auto n = key.size();
            if (entries.emplace(std::move(key), result).second) bytes += n;
        }
        return result;
    }
    size_t hit_count() const noexcept { return hits; }
    size_t count() const noexcept { return entries.size(); }
    size_t key_bytes() const noexcept { return bytes; }
};
}

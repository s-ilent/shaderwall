#pragma once
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
namespace sw12 {
// Per-adapter weak ownership. A failed generation is never handed to a new
// output, even if another output still holds the old generation alive.
template <class Key, class Value>
class AdapterPool {
    std::map<Key, std::weak_ptr<Value>> devices;

  public:
    template <class Healthy, class Create>
    std::shared_ptr<Value> get(const Key& key, Healthy healthy, Create create) {
        for (auto i = devices.begin(); i != devices.end();) {
            if (i->second.expired())
                i = devices.erase(i);
            else
                ++i;
        }
        auto i = devices.find(key);
        if (i != devices.end())
            if (auto old = i->second.lock(); old && healthy(*old)) return old;
        auto next = create();
        if (!next || !healthy(*next)) throw std::runtime_error("Cannot acquire healthy adapter generation");
        devices[key] = next;
        return next;
    }
    size_t size() const noexcept { return devices.size(); }
};
// Direct-queue order is enough to reuse an immutable asset after submission;
// its upload allocation must nevertheless survive until fence completion.
struct AssetPublication {
    bool submitted = false;
    uint64_t fence = 0;
    bool needs_recording() const noexcept { return !submitted; }
    void publish(uint64_t value) noexcept {
        if (!submitted && value && value != std::numeric_limits<uint64_t>::max()) {
            submitted = true;
            fence = value;
        }
    }
    bool retire_upload(uint64_t completed) noexcept {
        if (!fence || completed == std::numeric_limits<uint64_t>::max() || completed < fence) return false;
        fence = 0;
        return true;
    }
};
}

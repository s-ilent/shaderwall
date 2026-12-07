#include "d3d12_shared_policy.h"
#include "d3d12_frame_leases.h"
#include <cassert>
#include <iostream>
#include <limits>
struct Adapter {
    int serial;
    bool healthy = true;
};
int main() {
    using namespace sw12;
    AdapterPool<int, Adapter> pool;
    int creates = 0;
    auto healthy = [](const Adapter& a) { return a.healthy; };
    auto make = [&] { return std::make_shared<Adapter>(Adapter{++creates, true}); };
    auto a = pool.get(10, healthy, make), b = pool.get(10, healthy, make), c = pool.get(20, healthy, make);
    assert(a == b && a != c && creates == 2 && pool.size() == 2);
    a->healthy = false;
    auto d = pool.get(10, healthy, make);
    assert(d != a && d->serial == 3 && !a->healthy && b == a && pool.get(10, healthy, make) == d);
    assert(pool.get(20, healthy, make) == c);
    d.reset();
    c.reset();
    auto e = pool.get(30, healthy, make);
    assert(pool.size() == 1 && e->serial == 4);
    bool rejected = false;
    try {
        pool.get(40, healthy, [] { return std::shared_ptr<Adapter>{}; });
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected && pool.size() == 1);
    AssetPublication asset;
    assert(asset.needs_recording());
    asset.publish(0);
    asset.publish(std::numeric_limits<uint64_t>::max());
    assert(asset.needs_recording() && !asset.retire_upload(100));
    asset.publish(15);
    assert(!asset.needs_recording() && asset.fence == 15);
    asset.publish(19); // Another output doesn't extend the original upload fence.
    assert(asset.fence == 15 && !asset.retire_upload(14));
    assert(!asset.retire_upload(std::numeric_limits<uint64_t>::max()));
    assert(asset.retire_upload(15) && !asset.needs_recording() && !asset.retire_upload(19));
    // Two independent output frame slots share one adapter fence timeline.
    using Ref = std::shared_ptr<int>;
    FrameLeases<Ref, 2> first, second;
    auto query = std::make_shared<int>(99);
    std::weak_ptr<int> weak = query;
    first.hold(0, query);
    first.submitted(0, 20);
    second.hold(1, query);
    second.submitted(1, 25);
    query.reset();
    first.collect(21);
    second.collect(21);
    assert(!weak.expired() && !first.pending() && second.pending());
    second.collect(25);
    assert(weak.expired() && !second.pending());
    std::cout << "D3D12 shared policy PASS: adapter identity, failed generation replacement, upload publication, cross-output fence leases\n";
}

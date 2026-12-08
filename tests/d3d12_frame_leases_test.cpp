#include "d3d12_frame_leases.h"
#include <cassert>
#include <iostream>
#include <memory>
#include <limits>
using sw12::FrameLeases;
int main() {
    using Ref = std::shared_ptr<int>;
    FrameLeases<Ref, 2> slots;
    auto a = std::make_shared<int>(1), b = std::make_shared<int>(2);
    std::weak_ptr<int> oldA = a, oldB = b;
    slots.hold(0, a);
    slots.submitted(0, 10);
    slots.hold(1, b);
    slots.submitted(1, 20);
    a.reset();
    b.reset();
    slots.collect(9);
    assert(!oldA.expired() && !oldB.expired() && slots.pending());
    bool refused = false;
    try {
        slots.hold(0, std::make_shared<int>(3));
    } catch (const std::logic_error&) {
        refused = true;
    }
    assert(refused);
    slots.collect(10);
    assert(oldA.expired() && !oldB.expired());
    auto c = std::make_shared<int>(3);
    std::weak_ptr<int> oldC = c;
    slots.hold(0, c);
    c.reset();
    slots.collect(20);
    assert(oldB.expired() && !oldC.expired()); // Unsealed submission retained.
    slots.collect(std::numeric_limits<uint64_t>::max());
    assert(!oldC.expired()); // Device removal is not successful completion.
    slots.submitted(0, 21);
    slots.collect(21);
    assert(oldC.expired() && !slots.pending());
    // Shared PSO or LUT must survive until every referencing frame completes.
    auto shared = std::make_shared<int>(4);
    std::weak_ptr<int> oldShared = shared;
    slots.hold(0, shared);
    slots.submitted(0, 22);
    slots.hold(1, shared);
    slots.submitted(1, 23);
    shared.reset();
    slots.collect(22);
    assert(!oldShared.expired());
    slots.collect(23);
    assert(oldShared.expired() && !slots.pending());
    std::cout << "PASS: bounded frame retirement, shared leases, failed submission and device removal\n";
}

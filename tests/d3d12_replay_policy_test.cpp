#include "d3d12_replay_policy.h"
#include <cassert>
#include <iostream>
int main() {
    int p = 0, q = 0, l = 0, t = 0, u = 0, a = 0, b = 0;
    sw12::ReplayKey k{&p, &l, &t, &a};
    sw12::ReplayPolicy s;
    assert(!s.matches(k));
    s.recorded(k);
    assert(s.matches(k));
    assert(!s.matches({&q, &l, &t, &a}));
    assert(!s.matches({&p, nullptr, &t, &a}));
    assert(!s.matches({&p, &l, &u, &a}));
    assert(!s.matches({&p, &l, nullptr, &a}));
    assert(!s.matches({&p, &l, &t, &b}));
    s.reset();
    assert(!s.matches(k));
    unsigned n = 0;
    for (uint64_t last = 0; last < 256; ++last)
        for (uint64_t done = 0; done < 256; ++done)
            for (unsigned flags = 0; flags < 4; ++flags) {
                assert(sw12::replay_ready(done, last, flags & 1, flags & 2) == (done >= last && flags == 0));
                ++n;
            }
    assert(!sw12::replay_ready(UINT64_MAX, 0, false, false));
    assert(!sw12::replay_ready(UINT64_MAX, UINT64_MAX, false, false));
    std::cout << "PASS: " << n << " readiness cases and command identity invalidation\n";
}

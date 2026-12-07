#include "d3d12_graph_replay_policy.h"
#include "d3d12_replay_policy.h"
#include <cassert>
#include <iostream>
int main() {
    unsigned checks = 0;
    for (unsigned h = 0; h < 2; ++h)
        for (uint32_t f = 0; f < 65536; ++f) {
            assert(sw12::graph_replay_parity(h != 0, f) == (h ? f % 2 : 0));
            ++checks;
        }
    assert(sw12::graph_replay_parity(true, UINT32_MAX) == 1);
    assert(sw12::graph_replay_parity(true, 0) == 0);
    checks += 2;
    for (unsigned v = 0; v < 16; ++v) {
        assert(sw12::graph_replay_eligible(v & 1, v & 2, v & 4, v & 8) == (v == 11));
        ++checks;
    }
    int g, other, lut, timer, target, otherTarget, pipeline;
    sw12::ReplayKey key{nullptr, &lut, &timer, &target, &g, 0};
    sw12::ReplayPolicy cache;
    assert(!cache.matches(key));
    ++checks;
    cache.recorded(key);
    assert(cache.matches(key));
    ++checks;
    auto next = key;
    next.parity = 1;
    assert(!cache.matches(next));
    ++checks;
    next = key;
    next.graph = &other;
    assert(!cache.matches(next));
    ++checks;
    next = key;
    next.target = &otherTarget;
    assert(!cache.matches(next));
    ++checks;
    next = key;
    next.lut = nullptr;
    assert(!cache.matches(next));
    ++checks;
    next = key;
    next.timing = nullptr;
    assert(!cache.matches(next));
    ++checks;
    next = key;
    next.pipeline = &pipeline;
    assert(!cache.matches(next));
    ++checks;
    cache.reset();
    assert(!cache.matches(key));
    ++checks;
    std::cout << "PASS " << checks << " graph replay policy assertions\n";
}

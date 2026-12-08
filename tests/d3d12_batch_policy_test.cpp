#include "d3d12_batch_policy.h"
#include <cassert>
#include <iostream>
int main() {
    int owners[3]{}, outputs[8]{};
    unsigned cases = 0;
    for (unsigned mask = 0; mask < 6561; ++mask) {
        sw12::BatchPlan<8> plan;
        unsigned v = mask;
        for (unsigned i = 0; i < 8; ++i) {
            plan.add(&owners[v % 3], &outputs[i]);
            v /= 3;
        }
        assert(plan.jobs == 8 && plan.count <= 3);
        unsigned seen = 0;
        for (std::size_t g = 0; g < plan.count; ++g) {
            const auto& group = plan.groups[g];
            assert(group.count && group.owner);
            for (std::size_t j = 0; j < group.count; ++j) {
                const auto i = group.indices[j];
                assert(!(seen & (1u << i)));
                seen |= 1u << i;
                unsigned digit = mask;
                for (std::size_t k = 0; k < i; ++k) digit /= 3;
                assert(group.owner == &owners[digit % 3]);
                if (j) assert(group.indices[j - 1] < i);
            }
        }
        assert(seen == 255);
        ++cases;
    }
    sw12::BatchPlan<2> p;
    p.add(&owners[0], &outputs[0]);
    try {
        p.add(&owners[1], &outputs[0]);
        assert(false);
    } catch (const std::logic_error&) {
    }
    try {
        p.add(nullptr, &outputs[1]);
        assert(false);
    } catch (const std::logic_error&) {
    }
    p.add(&owners[1], &outputs[1]);
    try {
        p.add(&owners[2], &outputs[2]);
        assert(false);
    } catch (const std::logic_error&) {
    }
    assert(p.count == 2 && p.jobs == 2);
    std::cout << "PASS: " << cases << " eight-output adapter assignments; duplicate/null/overflow rejection\n";
}

#pragma once
#include <array>
#include <cstddef>
#include <stdexcept>
namespace sw12 {
// One group per exact adapter owner, not per adapter LUID. A group never
// spans device generations. Input contains only already-due, ready jobs.
template <std::size_t N>
struct BatchPlan {
    struct Group {
        const void* owner = nullptr;
        std::array<std::size_t, N> indices{};
        std::size_t count = 0;
    };
    std::array<Group, N> groups{};
    std::array<const void*, N> outputs{};
    std::size_t count = 0, jobs = 0;
    void add(const void* owner, const void* output) {
        if (!owner || !output || jobs == N) throw std::logic_error("Invalid batch job");
        for (std::size_t i = 0; i < jobs; ++i)
            if (outputs[i] == output) throw std::logic_error("Duplicate batch output");
        std::size_t g = 0;
        while (g < count && groups[g].owner != owner) ++g;
        if (g == count) {
            groups[g].owner = owner;
            ++count;
        }
        auto& group = groups[g];
        group.indices[group.count++] = jobs;
        outputs[jobs++] = output;
    }
};
}

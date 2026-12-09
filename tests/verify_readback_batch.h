#pragma once
// One outstanding result per lane; all lanes share a single ordered queue.
// No production renderer changes. On any exception the caller abandons the
// session and destroys its owning renderers (which drain submitted work).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
namespace swverify {
struct BatchCounts { size_t submissions = 0, waits = 0, reads = 0; };
// Load is outside frame waves: a lane's graph/pipeline is never replaced with
// unread results. The fence namespace is common to every submitted lane.
// Strict fence monotonicity is checked rather than assumed.
template<class Load, class Submit, class Wait, class Read>
BatchCounts readback_batches(size_t jobs, size_t width, unsigned frames,
                             Load load, Submit submit, Wait wait, Read read) {
    if (!width || width > 4 || !frames) throw std::invalid_argument("Invalid verification batch dimensions");
    BatchCounts counts;
    uint64_t previous = 0;
    for (size_t base = 0; base < jobs;) {
        const size_t count = std::min(width, jobs - base);
        for (size_t lane = 0; lane < count; ++lane) load(lane, base + lane);
        for (unsigned frame = 0; frame < frames; ++frame) {
            for (size_t lane = 0; lane < count; ++lane) {
                const uint64_t fence = submit(lane, base + lane, frame);
                if (fence <= previous) throw std::runtime_error("Nonmonotonic shared queue fence");
                previous = fence;
                ++counts.submissions;
            }
            wait(previous);
            ++counts.waits;
            for (size_t lane = 0; lane < count; ++lane) {
                read(lane, base + lane, frame);
                ++counts.reads;
            }
        }
        base += count;
    }
    return counts;
}
} // namespace swverify

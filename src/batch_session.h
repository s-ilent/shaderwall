#pragma once
// Multi-output submission batching. Only Direct3D 12 can form a batch, so the Direct3D 11 body is
// empty. The controller names the switch, the item, the counters and the dispatch for both.
#include "backend_pool.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
namespace swbatch {
inline bool enabled() {
#ifdef SW_D3D12_EXPERIMENT
    wchar_t value[2]{};
    return GetEnvironmentVariableW(L"SHADERWALL_D3D12_BATCH", value, 2) == 1 && value[0] == L'1';
#else
    return false;
#endif
}
// Submission counters live in one struct so dispatch and the run-end report share them.
struct Counters {
    std::uint64_t calls = 0, frames = 0, singletons = 0;
    std::size_t maxWidth = 0;
    double executeUs = 0, signalUs = 0;
};
#ifdef SW_D3D12_EXPERIMENT
using Item = swbackend::MultiRenderer::BatchItem;
// Admission is the renderer's own replay-readiness test; ordering is decided by the controller.
inline bool candidate(swbackend::MultiRenderer& r, int phase) { return r.batch_candidate(phase); }
template <class Data>
inline Item item(swbackend::MultiRenderer& r, const Data& data, int phase) {
    return {&r, data, phase};
}
// Groups the pending outputs by shared adapter device and submits each group in one call. A group
// of one, or one whose members are no longer replay-ready, falls back to a single submit.
template <std::size_t Cap, class Entry, class SubmitSingle, class FinishDraw, class BatchFailed>
inline void dispatch(Entry* pending, std::size_t count, Counters& c, SubmitSingle&& submitSingle, FinishDraw&& finishDraw,
    BatchFailed&& batchFailed) {
    if (!count) return;
    sw12::BatchPlan<Cap> plan;
    for (std::size_t i = 0; i < count; ++i) plan.add(pending[i].item.renderer->shared.get(), pending[i].output);
    for (std::size_t g = 0; g < plan.count; ++g) {
        const auto& group = plan.groups[g];
        if (group.count == 1) {
            ++c.singletons;
            submitSingle(pending[group.indices[0]]);
            continue;
        }
        std::array<swbackend::MultiRenderer::BatchItem, Cap> items{};
        bool eligible = true;
        for (std::size_t i = 0; i < group.count; ++i) {
            items[i] = pending[group.indices[i]].item;
            // A different output may have poisoned this shared owner during the scan. Keep the
            // ordinary recovery path.
            try {
                eligible &= items[i].renderer->batch_candidate(items[i].phase);
            } catch (const std::exception&) {
                eligible = false;
            }
        }
        if (!eligible) {
            for (std::size_t i = 0; i < group.count; ++i) submitSingle(pending[group.indices[i]]);
            continue;
        }
        try {
            const auto cost = swbackend::MultiRenderer::submit_batch(items, group.count);
            ++c.calls;
            c.frames += group.count;
            c.maxWidth = std::max(c.maxWidth, group.count);
            c.executeUs += cost.executeUs;
            c.signalUs += cost.signalUs;
        } catch (const std::exception& e) {
            for (std::size_t i = 0; i < group.count; ++i) batchFailed(*pending[group.indices[i]].output, e);
            continue;
        }
        // All frame fences and timing metadata are sealed. An individual Present failure must not
        // prevent accounting for other outputs.
        for (std::size_t i = 0; i < group.count; ++i) {
            const auto& job = pending[group.indices[i]];
            auto& p = *job.output;
            try {
                p.renderer->present_batch_item();
                finishDraw(p, job.at);
            } catch (const std::exception& e) {
                batchFailed(p, e);
            }
        }
    }
}
#else
// Direct3D 11 never admits an output, so the item is only ever named, never filled. It keeps the
// same shape as the batch item so the single-submit path compiles for both backends.
struct Item {
    swbackend::MultiRenderer* renderer = nullptr;
    Constants data{};
    int phase = 0;
};
inline bool candidate(swbackend::MultiRenderer&, int) { return false; }
template <class Data>
inline Item item(swbackend::MultiRenderer& r, const Data& data, int phase) {
    return {&r, data, phase};
}
template <std::size_t Cap, class Entry, class SubmitSingle, class FinishDraw, class BatchFailed>
inline void dispatch(Entry* pending, std::size_t count, Counters&, SubmitSingle&& submitSingle, FinishDraw&&,
    BatchFailed&&) {
    for (std::size_t i = 0; i < count; ++i) submitSingle(pending[i]);
}
#endif
} // namespace swbatch

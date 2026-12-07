#pragma once
// Multi-output submission batching. Only Direct3D 12 can form a batch, but the controller names
// the switch, the item type and the counters for both backends so it needs no branch.
#include "backend_pool.h"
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
#else
// Direct3D 11 never admits an output, so the item is only ever named, never filled.
struct Item {};
inline bool candidate(swbackend::MultiRenderer&, int) { return false; }
template <class Data>
inline Item item(swbackend::MultiRenderer&, const Data&, int) {
    return {};
}
#endif
} // namespace swbatch

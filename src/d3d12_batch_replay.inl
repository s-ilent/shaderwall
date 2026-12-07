// Included inside SingleRenderer. Only native replay hits are eligible; no
// graph publication, first LUT bake, new recording or benchmark identity I/O.
struct BatchItem {
    SingleRenderer* renderer = nullptr;
    Constants data{};
    int phase = -1;
};
struct BatchCost {
    double executeUs = 0, signalUs = 0;
};
bool batch_candidate(int phase) const {
    if (!replayEnabled || graph || !pipeline || shared->poisoned || swbench::active || unread || (lut && !lut->baked)) return false;
    const auto index = frame_index();
    const auto& frame = *frames[index];
    const bool timed = timing && timing->valid && phase >= 0;
    if (timed && !timing->available(index)) return false;
    const auto* back = offscreen ? offscreen->texture.Get() : chain->buffers[index].Get();
    const ReplayKey key{pipeline.get(), lut.get(), timed ? timing.get() : nullptr, back};
    return frame.executable && recorded[index].policy.matches(key) && replay_ready(gpu.completed(), frame.last, frame.recording, frame.dead);
}
// All items have been selected by the controller without consuming another
// DXGI reservation. Revalidate the whole set before touching mapped data.
template <std::size_t N>
static BatchCost submit_batch(const std::array<BatchItem, N>& items, std::size_t count) {
    if (count < 2 || count > N || !items[0].renderer) throw std::logic_error("Invalid replay batch size");
    auto owner = items[0].renderer->shared;
    std::array<Frame*, N> slots{};
    std::array<UINT, N> indices{};
    std::array<ID3D12CommandList*, N> lists{};
    for (std::size_t i = 0; i < count; ++i) {
        auto* r = items[i].renderer;
        if (!r || r->shared != owner || !r->batch_candidate(items[i].phase)) throw std::logic_error("Replay batch no longer eligible");
        for (std::size_t j = 0; j < i; ++j)
            if (items[j].renderer == r) throw std::logic_error("Duplicate replay batch renderer");
        indices[i] = r->frame_index();
        slots[i] = r->frames[indices[i]].get();
        lists[i] = slots[i]->list.Get();
    }
    // Nothing has reached the queue yet. A preparation failure cannot
    // invalidate a fence or advance a graph (graphs are excluded).
    for (std::size_t i = 0; i < count; ++i)
        items[i].renderer->update_native_constants(indices[i], items[i].data);
    for (std::size_t i = 0; i < count; ++i) items[i].renderer->submittedWork = true;
    const auto start = Profile::now();
    owner->queue->ExecuteCommandLists(static_cast<UINT>(count), lists.data());
    const auto signalStart = Profile::now();
    uint64_t fence = 0;
    try {
        fence = owner->signal();
    } catch (...) {
        // Every list may already be executing. Preserve the recorded
        // owners, prohibit allocator reuse and force adapter recovery.
        owner->poisoned = true;
        for (std::size_t i = 0; i < count; ++i) slots[i]->dead = true;
        throw;
    }
    const auto end = Profile::now();
    const BatchCost cost{double(signalStart - start) / 1000., double(end - signalStart) / 1000.};
    // Seal every slot BEFORE any Present can fail or tear down an output.
    for (std::size_t i = 0; i < count; ++i) {
        auto& r = *items[i].renderer;
        slots[i]->last = r.last = fence;
        ++r.replayHits;
        if (r.timing && r.timing->valid && items[i].phase >= 0)
            r.timing->submitted(static_cast<int>(indices[i]), fence, items[i].data.frame, items[i].phase);
        if (r.profile.on) {
            ++r.profile.hits;
            // Amortized share of the actual batch call, not per-list latency.
            r.profile.execHitUs += cost.executeUs / double(count);
            r.profile.signalHitUs += cost.signalUs / double(count);
        }
    }
    return cost;
}
void present_batch_item() {
    if (offscreen) {
        unread = !offscreen->sampleOnly;
        cadence.presented_ok();
    } else {
        const auto result = chain->swap->Present(1, 0);
        check(result, "D3D12 batched Present");
        if (result == S_OK) cadence.presented_ok();
    }
}

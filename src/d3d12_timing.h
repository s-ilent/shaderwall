#pragma once
#include "d3d12_device.h"
#include <array>
#include <cstring>

namespace sw12 {
inline ComPtr<ID3D12Resource> buffer(Device& gpu, UINT64 bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> resource;
    require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)), "D3D12 buffer");
    return resource;
}
// Query slots have independent lifetimes from command allocators: a completed
// sample must not be overwritten before the controller consumes it.
struct Timing {
    struct Slot {
        uint64_t fence = 0, frame = 0;
        int phase = -1;
        unsigned passMask = 0;
    };
    static constexpr UINT count = 16, queriesPerSlot = 12;
    static constexpr UINT64 slotBytes = queriesPerSlot * sizeof(uint64_t);
    std::array<Slot, count> slots{};
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> results;
    UINT64 frequency = 0;
    bool valid = false;
    unsigned skipped = 0, rejected = 0;
    explicit Timing(Device& gpu) {
        D3D12_QUERY_HEAP_DESC desc{};
        desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        desc.Count = count * queriesPerSlot;
        try {
            require(gpu.queue->GetTimestampFrequency(&frequency), "D3D12 timestamp frequency");
            require(gpu.device->CreateQueryHeap(&desc, IID_PPV_ARGS(&queries)), "D3D12 timestamp heap");
            results = buffer(gpu, count * queriesPerSlot * sizeof(uint64_t), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
            valid = frequency != 0;
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            queries.Reset();
            results.Reset();
        }
    }
    // A recorded list has fixed query indices. A completed but unconsumed
    // sample is still occupied; do not overwrite it on replay.
    bool available(UINT index) const noexcept {
        return valid && index < count && !slots[index].fence;
    }
    // Poll clears the metadata, but replay still resolves the recorded pass pairs.
    void resume_fixed(UINT index, unsigned passMask) {
        if (!available(index) || (passMask & ~31u)) throw std::logic_error("Invalid graph replay timestamp slot");
        slots[index].passMask = passMask;
    }
    int start_fixed(ID3D12GraphicsCommandList* list, UINT index) {
        if (!available(index)) throw std::logic_error("D3D12 replay timing slot occupied");
        slots[index].passMask = 0;
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index * queriesPerSlot);
        return static_cast<int>(index);
    }
    int start(ID3D12GraphicsCommandList* list) {
        if (!valid) return -1;
        for (UINT i = 0; i < count; ++i) {
            if (slots[i].fence) continue;
            slots[i].passMask = 0;
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * queriesPerSlot);
            return static_cast<int>(i);
        }
        ++skipped;
        return -1;
    }
    void pass_start(ID3D12GraphicsCommandList* list, int slot, unsigned id) {
        if (slot < 0) return;
        slots[static_cast<UINT>(slot)].passMask |= 1u << id;
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(slot) * queriesPerSlot + 2 + 2 * id);
    }
    void pass_end(ID3D12GraphicsCommandList* list, int slot, unsigned id) {
        if (slot >= 0) list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(slot) * queriesPerSlot + 3 + 2 * id);
    }
    void end(ID3D12GraphicsCommandList* list, int slot) {
        if (slot < 0) return;
        const UINT i = static_cast<UINT>(slot), base = i * queriesPerSlot;
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, base + 1);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, base, 2, results.Get(), UINT64(i) * slotBytes);
        for (UINT id = 0; id < 5; ++id)
            if (slots[i].passMask & (1u << id)) {
                const UINT pair = 2 + id * 2;
                list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, base + pair, 2, results.Get(), UINT64(i) * slotBytes + pair * sizeof(uint64_t));
            }
    }
    void submitted(int slot, uint64_t fence, uint64_t frame, int phase) {
        if (slot >= 0) {
            auto& s = slots[static_cast<UINT>(slot)];
            s.fence = fence;
            s.frame = frame;
            s.phase = phase;
        }
    }
    template <class F, class P>
    void poll(Device& gpu, F f, P perPass) {
        if (!valid || !pending() || FAILED(gpu.device->GetDeviceRemovedReason())) return;
        const auto done = gpu.completed();
        for (UINT i = 0; i < count; ++i) {
            auto& s = slots[i];
            if (!s.fence || s.fence > done) continue;
            const D3D12_RANGE read{SIZE_T(i) * slotBytes, SIZE_T(i + 1) * slotBytes}, noWrite{0, 0};
            void* mapped = nullptr;
            uint64_t ticks[queriesPerSlot]{};
            const auto hr = results->Map(0, &read, &mapped);
            if (SUCCEEDED(hr)) {
                const auto* src = static_cast<const unsigned char*>(mapped) + read.Begin;
                std::memcpy(ticks, src, 2 * sizeof(uint64_t));
                for (UINT id = 0; id < 5; ++id)
                    if (s.passMask & (1u << id)) {
                        const UINT pair = 2 + id * 2;
                        std::memcpy(ticks + pair, src + pair * sizeof(uint64_t), 2 * sizeof(uint64_t));
                    }
                results->Unmap(0, &noWrite);
            }
            const auto sample = s;
            s = {};
            bool bad = FAILED(hr) || ticks[1] < ticks[0];
            for (UINT id = 0; id < 5; ++id)
                if (sample.passMask & (1u << id)) {
                    const UINT pair = 2 + id * 2;
                    bad |= ticks[pair] < ticks[0] || ticks[pair + 1] > ticks[1] || ticks[pair + 1] < ticks[pair];
                }
            if (bad) {
                ++rejected;
                continue;
            }
            auto ms = [&](uint64_t a, uint64_t b) { return 1000. * double(b - a) / double(frequency); };
            f(sample.phase, sample.frame, ms(ticks[0], ticks[1]));
            for (UINT id = 0; id < 5; ++id)
                if (sample.passMask & (1u << id)) {
                    const UINT pair = 2 + id * 2;
                    perPass(sample.phase, sample.frame, id, ms(ticks[pair], ticks[pair + 1]));
                }
        }
    }
    unsigned pending() const {
        unsigned n = 0;
        for (const auto& s : slots) n += s.fence != 0;
        return n;
    }
};
}

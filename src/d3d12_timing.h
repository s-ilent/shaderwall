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
    };
    static constexpr UINT count = 16;
    std::array<Slot, count> slots{};
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> results;
    UINT64 frequency = 0;
    bool valid = false;
    unsigned skipped = 0, rejected = 0;
    explicit Timing(Device& gpu) {
        D3D12_QUERY_HEAP_DESC desc{};
        desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        desc.Count = count * 2;
        try {
            require(gpu.queue->GetTimestampFrequency(&frequency), "D3D12 timestamp frequency");
            require(gpu.device->CreateQueryHeap(&desc, IID_PPV_ARGS(&queries)), "D3D12 timestamp heap");
            results = buffer(gpu, count * 2 * sizeof(uint64_t), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
            valid = frequency != 0;
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            queries.Reset();
            results.Reset();
        }
    }
    int start(ID3D12GraphicsCommandList* list) {
        if (!valid) return -1;
        for (UINT i = 0; i < count; ++i) {
            if (slots[i].fence) continue;
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 2);
            return static_cast<int>(i);
        }
        ++skipped;
        return -1;
    }
    void end(ID3D12GraphicsCommandList* list, int slot) {
        if (slot < 0) return;
        const UINT i = static_cast<UINT>(slot);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 2 + 1);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 2, 2, results.Get(), UINT64(i) * 16);
    }
    void submitted(int slot, uint64_t fence, uint64_t frame, int phase) {
        if (slot >= 0) slots[static_cast<UINT>(slot)] = {fence, frame, phase};
    }
    template <class F, class P>
    void poll(Device& gpu, F f, P) {
        if (!valid || !pending() || FAILED(gpu.device->GetDeviceRemovedReason())) return;
        const auto done = gpu.completed();
        for (UINT i = 0; i < count; ++i) {
            auto& s = slots[i];
            if (!s.fence || s.fence > done) continue;
            const D3D12_RANGE read{SIZE_T(i) * 16, SIZE_T(i + 1) * 16}, noWrite{0, 0};
            void* mapped = nullptr;
            uint64_t ticks[2]{};
            const auto hr = results->Map(0, &read, &mapped);
            if (SUCCEEDED(hr)) {
                std::memcpy(ticks, static_cast<const unsigned char*>(mapped) + read.Begin, sizeof(ticks));
                results->Unmap(0, &noWrite);
            }
            const auto sample = s;
            s = {};
            if (FAILED(hr) || ticks[1] < ticks[0])
                ++rejected;
            else
                f(sample.phase, sample.frame, 1000. * double(ticks[1] - ticks[0]) / double(frequency));
        }
    }
    unsigned pending() const {
        unsigned n = 0;
        for (const auto& s : slots) n += s.fence != 0;
        return n;
    }
};
}

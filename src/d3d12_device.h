#pragma once
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "hdr_output.h"
#include "d3d12_replay_policy.h"
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace sw12 {
using Microsoft::WRL::ComPtr;
using swhdr::require;
struct Event {
    HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Event() {
        if (!handle) throw std::runtime_error("D3D12 fence event creation failed");
    }
    ~Event() { CloseHandle(handle); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
};
// All submission is owned by the controller's render thread. No background queue.
struct Device {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    Event event;
    uint64_t next = 1;
    // Capture the requested mode once per device, including lazy graph/LUT roots.
    const bool wallpaperRoot11Requested = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_ROOT11", value, 2) == 1 && value[0] == L'1';
    }();
    explicit Device(IDXGIAdapter1* selected = nullptr, bool warp = false, bool debug = false) {
        if (selected && warp) throw std::runtime_error("Select either a hardware adapter or WARP");
        if (debug) {
            ComPtr<ID3D12Debug> layer;
            require(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "D3D12 debug layer");
            layer->EnableDebugLayer();
        }
        require(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "D3D12 factory");
        if (warp)
            require(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "D3D12 WARP adapter");
        else if (selected)
            adapter = selected;
        else {
            for (UINT i = 0;; ++i) {
                ComPtr<IDXGIAdapter1> candidate;
                const auto hr = factory->EnumAdapters1(i, &candidate);
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                require(hr, "D3D12 adapter enumeration");
                DXGI_ADAPTER_DESC1 desc{};
                require(candidate->GetDesc1(&desc), "D3D12 adapter description");
                if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && SUCCEEDED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) {
                    adapter = candidate;
                    break;
                }
            }
            if (!adapter) throw std::runtime_error("No D3D12 hardware adapter");
        }
        require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "D3D12 device");
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        require(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "D3D12 direct queue");
        require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "D3D12 fence");
    }
    // GetDeviceRemovedReason is cheap and stays meaningful after the fence has been invalidated,
    // so callers can tell a lost device from an ordinary wait failure.
    HRESULT removal_reason() const { return device->GetDeviceRemovedReason(); }
    uint64_t completed() const {
        const auto value = fence->GetCompletedValue();
        if (value == std::numeric_limits<uint64_t>::max()) {
            require(removal_reason(), "D3D12 device removed");
            throw std::runtime_error("D3D12 fence invalidated");
        }
        return value;
    }
    uint64_t signal() {
        if (next == std::numeric_limits<uint64_t>::max()) throw std::runtime_error("D3D12 fence exhausted");
        const auto value = next;
        require(queue->Signal(fence.Get(), value), "D3D12 queue signal");
        ++next;
        return value;
    }
    // For offscreen readback and controlled teardown, not the steady-state pacer. Bounded because
    // the fence only snaps to the removal sentinel once removal is final: a hung device would
    // otherwise block the render thread here with no way out.
    void wait(uint64_t value, DWORD timeoutMs = 5000) {
        if (completed() >= value) return;
        require(fence->SetEventOnCompletion(value, event.handle), "D3D12 fence event");
        for (;;) {
            const auto result = WaitForSingleObject(event.handle, timeoutMs);
            if (result == WAIT_OBJECT_0) break;
            if (result != WAIT_TIMEOUT) throw std::runtime_error("D3D12 fence wait failed");
            require(removal_reason(), "D3D12 device removed while waiting");
            throw std::runtime_error("D3D12 fence wait timed out");
        }
        if (completed() < value) throw std::runtime_error("D3D12 fence did not complete");
    }
};
// Opt-in CPU stage profiling. Off unless SHADERWALL_CPU_PROFILE=1. ExecuteCommandLists is measured
// separately on the recording and the replay path, because a previously submitted list is not
// guaranteed to cost the same as a freshly recorded one.
struct Profile {
    bool on = false;
    uint64_t records = 0, hits = 0;
    double beginUs = 0, recordUs = 0, closeUs = 0, execUs = 0, signalUs = 0;
    double execHitUs = 0, signalHitUs = 0;
    Profile() {
        wchar_t v[2]{};
        on = GetEnvironmentVariableW(L"SHADERWALL_CPU_PROFILE", v, 2) == 1 && v[0] == L'1';
    }
    static uint64_t now() {
        return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    void report() const {
        if (!on || (!records && !hits)) return;
        const auto per = [](double v, uint64_t n) { return n ? v / double(n) : 0.; };
        std::cout << "CPU profile: records=" << records << " hits=" << hits << " (us/frame) begin=" << per(beginUs, records) << " record=" << per(recordUs, records) << " close=" << per(closeUs, records)
                  << " execute=" << per(execUs, records) << " signal=" << per(signalUs, records) << " | replay execute=" << per(execHitUs, hits) << " signal=" << per(signalHitUs, hits) << '\n';
    }
};
// A frame slot owns one allocator and one list. The list must be closed before the allocator is
// reset, so the slot records whether it is recording and whether a submit failed after the list
// reached the queue: a stale 'last' would otherwise let begin() reset an allocator the GPU is
// still reading.
struct Frame {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t last = 0;
    bool recording = false;
    bool dead = false, executable = false;
    explicit Frame(Device& gpu) {
        require(gpu.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "D3D12 allocator");
        require(gpu.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "D3D12 command list");
        require(list->Close(), "D3D12 initial close");
    }
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
    // False means the slot is unusable this frame; the caller skips the frame rather than stalling.
    bool begin(Device& gpu) {
        if (!replay_ready(gpu.completed(), last, recording, dead)) return false;
        executable = false;
        require(allocator->Reset(), "D3D12 allocator reset");
        require(list->Reset(allocator.Get(), nullptr), "D3D12 list reset");
        recording = true;
        return true;
    }
    uint64_t submit(Device& gpu, Profile* profile = nullptr) {
        if (!recording) throw std::runtime_error("D3D12 frame is not recording");
        const auto closeStart = Profile::now();
        require(list->Close(), "D3D12 list close");
        if (profile && profile->on) profile->closeUs += double(Profile::now() - closeStart) / 1000.;
        recording = false;
        executable = true;
        return execute(gpu, profile, false);
    }
    // Do not reset either object: the closed list and allocator storage are
    // still valid. The caller must protect mutable resource contents as well.
    uint64_t replay(Device& gpu, Profile* profile = nullptr) {
        if (!executable || !replay_ready(gpu.completed(), last, recording, dead))
            throw std::runtime_error("D3D12 replay slot not ready");
        return execute(gpu, profile, true);
    }
    void discard(Device& gpu) {
        if (!begin(gpu)) throw std::runtime_error("D3D12 discard slot not ready");
        require(list->Close(), "D3D12 discard close");
        recording = false;
    }

  private:
    uint64_t execute(Device& gpu, Profile* profile = nullptr, bool replayPath = false) {
        const auto execStart = Profile::now();
        ID3D12CommandList* lists[]{list.Get()};
        gpu.queue->ExecuteCommandLists(1, lists);
        const auto signalStart = Profile::now();
        try {
            last = gpu.signal();
        } catch (...) {
            dead = true;
            throw;
        }
        if (profile && profile->on) {
            const auto end = Profile::now();
            const double exec = double(signalStart - execStart) / 1000., sig = double(end - signalStart) / 1000.;
            if (replayPath) {
                profile->execHitUs += exec;
                profile->signalHitUs += sig;
            } else {
                profile->execUs += exec;
                profile->signalUs += sig;
            }
        }
        return last;
    }
};
inline void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    if (before == after) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}
}

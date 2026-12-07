#pragma once
// Included after the renderer and ImGui headers. One direct queue serves UI,
// preview draws and thumbnail uploads. Application SRVs are pinned per UI frame.
#include "d3d12_single.h"
#include "d3d12_editor_policy.h"
#include "backends/imgui_impl_dx12.h"
#include <optional>
#include <cstddef>
#include <vector>
namespace sw12 {
struct EditorDescriptors {
    static constexpr size_t capacity = 4096;
    using Slots = DescriptorSlots<capacity>;
    Slots slots;
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT stride = 0;
    std::array<std::optional<Slots::Token>, capacity> fonts{};
    explicit EditorDescriptors(Device& gpu) {
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        d.NumDescriptors = static_cast<UINT>(capacity);
        d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        require(gpu.device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap)), "Editor SRV heap");
        stride = gpu.device->GetDescriptorHandleIncrementSize(d.Type);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(size_t index) const {
        auto h = heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += index * stride;
        return h;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(size_t index) const {
        auto h = heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr += index * stride;
        return h;
    }
    void font_alloc(D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g) {
        const auto t = slots.acquire();
        fonts[t.index] = t;
        *c = cpu(t.index);
        *g = gpu(t.index);
    }
    void font_free(D3D12_CPU_DESCRIPTOR_HANDLE c, D3D12_GPU_DESCRIPTOR_HANDLE g) {
        const auto i = descriptor_index(cpu(0).ptr, c.ptr, stride, capacity);
        if (g.ptr != gpu(i).ptr || !fonts[i] || !slots.release(*fonts[i])) throw std::runtime_error("Invalid ImGui font descriptor release");
        fonts[i].reset();
    }
};
struct EditorTexture {
    std::shared_ptr<EditorDescriptors> descriptors;
    ComPtr<ID3D12Resource> texture;
    EditorDescriptors::Slots::Token slot;
    EditorTexture(std::shared_ptr<EditorDescriptors> heap, ID3D12Resource* resource, ID3D12Device* dev)
        : descriptors(std::move(heap)), texture(resource), slot(descriptors->slots.acquire()) {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = resource->GetDesc().Format;
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(resource, &d, descriptors->cpu(slot.index));
    }
    ~EditorTexture() { (void)descriptors->slots.release(slot); }
    EditorTexture(const EditorTexture&) = delete;
    EditorTexture& operator=(const EditorTexture&) = delete;
    ImTextureID id() const { return static_cast<ImTextureID>(descriptors->gpu(slot.index).ptr); }
};
struct EditorCapture {
    UINT width = 0, height = 0;
    std::string rgba;
};
struct EditorGpu {
    static constexpr UINT count = 2;
    std::shared_ptr<AdapterGpu> shared;
    Device& gpu;
    std::shared_ptr<EditorDescriptors> descriptors;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    UINT stride = 0;
    std::array<ComPtr<ID3D12Resource>, count> backs{};
    struct Slot {
        std::unique_ptr<Frame> frame;
        std::vector<std::shared_ptr<EditorTexture>> images;
        std::vector<ComPtr<ID3D12Resource>> uploads;
    };
    std::array<Slot, count> slots;
    UINT serial = 0, lastBack = 0;
    bool open = false, rendered = false, initialized = false;
    explicit EditorGpu(HWND hwnd, bool warp, bool debug = false)
        : shared(std::make_shared<AdapterGpu>(nullptr, debug, warp)), gpu(*shared), descriptors(std::make_shared<EditorDescriptors>(gpu)) {
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = count;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        d.Scaling = DXGI_SCALING_STRETCH;
        ComPtr<IDXGISwapChain1> s;
        require(gpu.factory->CreateSwapChainForHwnd(gpu.queue.Get(), hwnd, &d, nullptr, nullptr, &s), "Editor HWND swapchain");
        require(s.As(&swap), "Editor swapchain3");
        require(gpu.factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER), "Editor window association");
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = count;
        require(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvs)), "Editor RTV heap");
        stride = gpu.device->GetDescriptorHandleIncrementSize(hd.Type);
        targets();
        for (auto& slot : slots) slot.frame = std::make_unique<Frame>(gpu);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE view(UINT i) const {
        auto h = rtvs->GetCPUDescriptorHandleForHeapStart();
        h.ptr += i * stride;
        return h;
    }
    void targets() {
        for (UINT i = 0; i < count; ++i) {
            require(swap->GetBuffer(i, IID_PPV_ARGS(&backs[i])), "Editor backbuffer");
            gpu.device->CreateRenderTargetView(backs[i].Get(), nullptr, view(i));
        }
    }
    void init_imgui() {
        ImGui_ImplDX12_InitInfo i{};
        i.Device = gpu.device.Get();
        i.CommandQueue = gpu.queue.Get();
        i.NumFramesInFlight = count;
        i.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        i.DSVFormat = DXGI_FORMAT_UNKNOWN;
        i.UserData = descriptors.get();
        i.SrvDescriptorHeap = descriptors->heap.Get();
        i.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* p, D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g) { static_cast<EditorDescriptors*>(p->UserData)->font_alloc(c, g); };
        i.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* p, D3D12_CPU_DESCRIPTOR_HANDLE c, D3D12_GPU_DESCRIPTOR_HANDLE g) { static_cast<EditorDescriptors*>(p->UserData)->font_free(c, g); };
        if (!ImGui_ImplDX12_Init(&i)) throw std::runtime_error("ImGui DX12 init failed");
        initialized = true;
    }
    Slot& current() { return slots[serial % count]; }
    void begin() {
        if (open || shared->poisoned) throw std::runtime_error("Invalid editor frame state");
        auto& s = current();
        // Only wait on reuse, not after every Present. The ImGui vertex/index
        // ring is indexed by submitted UI frame, not by the swapchain index.
        if (gpu.completed() < s.frame->last) gpu.wait(s.frame->last);
        s.images.clear();
        s.uploads.clear();
        if (!s.frame->begin(gpu)) throw std::runtime_error("Editor allocator unavailable");
        open = true;
    }
    std::shared_ptr<EditorTexture> wrap(ID3D12Resource* texture) {
        if (!texture) throw std::runtime_error("Missing editor texture");
        ComPtr<ID3D12Device> owner;
        require(texture->GetDevice(IID_PPV_ARGS(&owner)), "Editor texture device");
        if (owner.Get() != gpu.device.Get()) throw std::runtime_error("Foreign editor texture device");
        return std::make_shared<EditorTexture>(descriptors, texture, gpu.device.Get());
    }
    ImTextureID use(const std::shared_ptr<EditorTexture>& image) {
        if (!image) return ImTextureID_Invalid;
        if (!open || image->descriptors != descriptors) throw std::runtime_error("Editor texture used outside its frame");
        current().images.push_back(image);
        return image->id();
    }
    std::shared_ptr<EditorTexture> upload(const void* pixels, UINT w, UINT h) {
        if (!open || !pixels || !w || !h || w > 4096 || h > 4096) throw std::runtime_error("Invalid editor texture upload");
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> tex;
        require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex)), "Editor texture");
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT rows = 0;
        UINT64 row = 0, total = 0;
        gpu.device->GetCopyableFootprints(&d, 0, 1, 0, &fp, &rows, &row, &total);
        if (rows != h || row != UINT64(w) * 4 || !total) throw std::runtime_error("Editor upload footprint");
        auto staging = buffer(gpu, total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* ptr = nullptr;
        D3D12_RANGE empty{0, 0};
        require(staging->Map(0, &empty, &ptr), "Editor upload map");
        for (UINT y = 0; y < h; ++y) std::memcpy(static_cast<char*>(ptr) + fp.Offset + size_t(y) * fp.Footprint.RowPitch, static_cast<const char*>(pixels) + size_t(y) * size_t(row), size_t(row));
        staging->Unmap(0, nullptr);
        auto image = wrap(tex.Get());
        current().uploads.push_back(staging);
        current().images.push_back(image);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = staging.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = fp;
        dst.pResource = tex.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        auto* list = current().frame->list.Get();
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return image;
    }
    void render(ImDrawData* data, const float clear[4], bool present) {
        if (!open) throw std::runtime_error("Editor frame not open");
        auto& s = current();
        auto* list = s.frame->list.Get();
        const auto i = swap->GetCurrentBackBufferIndex();
        if (i >= count) throw std::runtime_error("Invalid editor backbuffer index");
        transition(list, backs[i].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const auto r = view(i);
        list->OMSetRenderTargets(1, &r, FALSE, nullptr);
        list->ClearRenderTargetView(r, clear, 0, nullptr);
        ID3D12DescriptorHeap* heaps[]{descriptors->heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        ImGui_ImplDX12_RenderDrawData(data, list);
        transition(list, backs[i].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        try {
            s.frame->submit(gpu);
        } catch (...) {
            shared->poisoned = true;
            throw;
        }
        open = false;
        if (data->DisplaySize.x > 0 && data->DisplaySize.y > 0) ++serial;
        lastBack = i;
        rendered = true;
        if (present) require(swap->Present(1, 0), "Settings present");
    }
    void drain() {
        if (open) throw std::runtime_error("Cannot drain an open editor frame");
        gpu.wait(gpu.signal());
        for (auto& s : slots) {
            s.images.clear();
            s.uploads.clear();
        }
    }
    void resize(UINT w, UINT h) {
        if (!w || !h) return;
        drain();
        for (auto& b : backs) b.Reset();
        require(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0), "Settings resize");
        targets();
        rendered = false;
    }
    // Readback is for hidden fixture/export only, not a live GUI frame.
    EditorCapture capture() {
        if (!rendered || open) throw std::runtime_error("No completed editor image");
        auto* tex = backs[lastBack].Get();
        const auto d = tex->GetDesc();
        if (!d.Width || !d.Height || d.Width > 16384 || d.Height > 16384 || d.Width * d.Height > 32u * 1024u * 1024u) throw std::runtime_error("Editor export too large");
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT rows = 0;
        UINT64 row = 0, total = 0;
        gpu.device->GetCopyableFootprints(&d, 0, 1, 0, &fp, &rows, &row, &total);
        if (rows != d.Height || row != d.Width * 4 || !total) throw std::runtime_error("Editor capture footprint");
        auto read = buffer(gpu, total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        Frame frame(gpu);
        if (!frame.begin(gpu)) throw std::runtime_error("Editor capture allocator");
        auto* list = frame.list.Get();
        transition(list, tex, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = tex;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = read.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = fp;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, tex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
        gpu.wait(frame.submit(gpu));
        EditorCapture out{static_cast<UINT>(d.Width), d.Height, std::string(size_t(row) * rows, '\0')};
        void* ptr = nullptr;
        D3D12_RANGE range{SIZE_T(fp.Offset), SIZE_T(total)}, empty{0, 0};
        require(read->Map(0, &range, &ptr), "Editor readback map");
        for (UINT y = 0; y < rows; ++y) std::memcpy(out.rgba.data() + size_t(y) * size_t(row), static_cast<const char*>(ptr) + fp.Offset + size_t(y) * fp.Footprint.RowPitch, size_t(row));
        read->Unmap(0, &empty);
        return out;
    }
    void verify_debug() {
        if (!shared->debugEnabled) return;
        drain();
        ComPtr<ID3D12InfoQueue> q;
        require(gpu.device.As(&q), "Editor debug info queue");
        bool clean = true;
        for (UINT64 i = 0; i < q->GetNumStoredMessages(); ++i) {
            SIZE_T bytes = 0;
            require(q->GetMessage(i, nullptr, &bytes), "Editor debug message size");
            std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
            auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            require(q->GetMessage(i, msg, &bytes), "Editor debug message");
            std::cerr << msg->Severity << ": " << msg->pDescription << '\n';
            OutputDebugStringA(msg->pDescription);
            if (msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) clean = false;
        }
        if (!clean) throw std::runtime_error("Editor D3D12 debug warnings/errors");
    }
    void shutdown() {
        if (!initialized) return;
        // No GPU submission may still reference ImGui-owned font resources. An
        // exceptional exit abandons any recording that was never submitted.
        if (open) {
            (void)current().frame->list->Close();
            open = false;
        }
        // Never re-enter once the ImGui context has been destroyed.
        initialized = false;
        drain();
        ImGui_ImplDX12_Shutdown();
        for (auto& s : slots) s.frame.reset();
        for (auto& b : backs) b.Reset();
        swap.Reset();
        rtvs.Reset();
    }
    ~EditorGpu() {
        try {
            shutdown();
        } catch (const std::exception& e) {
            std::cerr << "Editor D3D12 teardown: " << e.what() << '\n';
        }
    }
};
}

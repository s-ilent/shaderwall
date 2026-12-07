#pragma once
#include "d3d12_graph_layout.h"
#include "d3d12_shared_policy.h"
#include "d3d12_timing.h"
#include "d3d12_lut.h"
#include "render_graph.h"
namespace sw12 {
struct GraphHeap {
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT stride = 0;
    GraphHeap() = default;
    GraphHeap(Device& gpu, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool visible) {
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = type;
        d.NumDescriptors = count;
        d.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        require(gpu.device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap)), "Graph descriptor heap");
        stride = gpu.device->GetDescriptorHandleIncrementSize(type);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT i) const {
        auto h = heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T(i) * stride;
        return h;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle(UINT i) const {
        auto h = heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr += UINT64(i) * stride;
        return h;
    }
};
inline void graph_transition(ID3D12GraphicsCommandList* list, ID3D12Resource* tex, UINT sub, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {tex, sub, from, to};
    list->ResourceBarrier(1, &b);
}
inline void graph_target(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT w, UINT h) {
    D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    D3D12_RECT rect{0, 0, LONG(w), LONG(h)};
    list->RSSetViewports(1, &vp);
    list->RSSetScissorRects(1, &rect);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}
struct GraphTexture {
    UINT w, h, slices, levels;
    DXGI_FORMAT format;
    bool asset;
    ComPtr<ID3D12Resource> texture, staging;
    GraphHeap srv, rtv, mipSrv;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
    float time = 0;
    // Asset initialization is published only after successful queue submission.
    AssetPublication publication;
    void submitted(uint64_t fence) noexcept {
        if (asset) publication.publish(fence);
    }
    void collect(uint64_t completed) noexcept {
        if (publication.retire_upload(completed)) {
            staging.Reset();
            footprints.clear();
        }
    }
    GraphTexture(Device& gpu, UINT width, UINT height, UINT faces, DXGI_FORMAT fmt, bool mips, bool isAsset)
        : w(width), h(height), slices(faces), levels(mip_count(w, h, mips)), format(fmt), asset(isAsset) {
        const bool render = !asset || levels > 1;
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
        support.Format = format;
        require(gpu.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)), "Graph format support");
        const auto needed = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE |
            (render ? D3D12_FORMAT_SUPPORT1_RENDER_TARGET : 0) | (levels > 1 ? D3D12_FORMAT_SUPPORT1_MIP : 0) | (slices == 6 ? D3D12_FORMAT_SUPPORT1_TEXTURECUBE : 0);
        if ((support.Support1 & needed) != needed) throw std::runtime_error("Unsupported D3D12 graph texture format");
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = static_cast<UINT16>(slices);
        d.MipLevels = static_cast<UINT16>(levels);
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Flags = render ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE;
        // A render target that is cleared at record time needs the creation-time clear value,
        // otherwise the debug layer warns that no fast clear path was declared and the driver
        // may fall back to a slower clear. The zeros match the clear recorded below.
        D3D12_CLEAR_VALUE clear{};
        if (render) clear.Format = format;
        require(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                    asset ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_RENDER_TARGET, render ? &clear : nullptr, IID_PPV_ARGS(&texture)),
            "Graph texture allocation");
        srv = GraphHeap(gpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, false);
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = format;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (slices == 6) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube.MipLevels = levels;
        } else {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Texture2D.MipLevels = levels;
        }
        gpu.device->CreateShaderResourceView(texture.Get(), &view, srv.cpu(0));
        if (render) {
            rtv = GraphHeap(gpu, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, levels * slices, false);
            for (UINT s = 0; s < slices; ++s)
                for (UINT m = 0; m < levels; ++m) {
                    D3D12_RENDER_TARGET_VIEW_DESC v{};
                    v.Format = format;
                    v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                    v.Texture2DArray.MipSlice = m;
                    v.Texture2DArray.FirstArraySlice = s;
                    v.Texture2DArray.ArraySize = 1;
                    gpu.device->CreateRenderTargetView(texture.Get(), &v, rtv.cpu(subresource(m, s, levels)));
                }
        }
        if (levels > 1) {
            mipSrv = GraphHeap(gpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, (levels - 1) * slices, true);
            for (UINT s = 0; s < slices; ++s)
                for (UINT m = 0; m + 1 < levels; ++m) {
                    D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                    v.Format = format;
                    v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                    v.Texture2DArray.MostDetailedMip = m;
                    v.Texture2DArray.MipLevels = 1;
                    v.Texture2DArray.FirstArraySlice = s;
                    v.Texture2DArray.ArraySize = 1;
                    gpu.device->CreateShaderResourceView(texture.Get(), &v, mipSrv.cpu(s * (levels - 1) + m));
                }
        }
    }
    void upload_faces(Device& gpu, IWICImagingFactory* factory, const swp::Asset& a, swgraph::Pixels first) {
        // Base-level footprints only; each face begins at the placement alignment.
        footprints.resize(slices);
        UINT64 total = 0;
        const auto d = texture->GetDesc();
        for (UINT s = 0; s < slices; ++s) {
            total = (total + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) & ~(UINT64(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT) - 1);
            UINT64 bytes = 0;
            UINT rows = 0;
            UINT64 rowBytes = 0;
            gpu.device->GetCopyableFootprints(&d, subresource(0, s, levels), 1, total, &footprints[s], &rows, &rowBytes, &bytes);
            if (rows != h || rowBytes != UINT64(w) * 4 || !bytes || footprints[s].Offset != total) throw std::runtime_error("Invalid graph upload footprint");
            // Use the actual offset plus full padded rows, not an assumed totalBytes convention.
            total = footprints[s].Offset + UINT64(footprints[s].Footprint.RowPitch) * h;
        }
        staging = buffer(gpu, total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* raw = nullptr;
        const D3D12_RANGE noRead{0, 0};
        require(staging->Map(0, &noRead, &raw), "Graph asset upload map");
        try {
            for (UINT s = 0; s < slices; ++s) {
                auto p = s == 0 ? std::move(first) : swgraph::decode(factory, a.faces[s], (a.flags & 1) != 0);
                if (p.w != w || p.h != h) throw std::runtime_error("Cubemap face dimensions differ");
                for (UINT y = 0; y < h; ++y) std::memcpy(static_cast<unsigned char*>(raw) + footprints[s].Offset + UINT64(y) * footprints[s].Footprint.RowPitch, p.rgba.data() + size_t(y) * w * 4, size_t(w) * 4);
            }
        } catch (...) {
            staging->Unmap(0, nullptr);
            throw;
        }
        staging->Unmap(0, nullptr);
    }
    void initialize(ID3D12GraphicsCommandList* list) {
        if (!asset) {
            const float zero[4]{};
            for (UINT i = 0; i < levels * slices; ++i) list->ClearRenderTargetView(rtv.cpu(i), zero, 0, nullptr);
            transition(list, texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            return;
        }
        for (UINT s = 0; s < slices; ++s) {
            D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
            src.pResource = staging.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = footprints[s];
            dst.pResource = texture.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = subresource(0, s, levels);
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        transition(list, texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    void mips(ID3D12GraphicsCommandList* list, ID3D12RootSignature* root, ID3D12PipelineState* pipeline) {
        if (levels == 1) return;
        ID3D12DescriptorHeap* heaps[]{mipSrv.heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root);
        list->SetPipelineState(pipeline);
        for (UINT s = 0; s < slices; ++s)
            for (UINT m = 1; m < levels; ++m) {
                UINT sub = subresource(m, s, levels);
                graph_transition(list, texture.Get(), sub, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                graph_target(list, rtv.cpu(sub), std::max(1u, w >> m), std::max(1u, h >> m));
                list->SetGraphicsRootDescriptorTable(0, mipSrv.gpu_handle(s * (levels - 1) + m - 1));
                list->DrawInstanced(3, 1, 0, 0);
                graph_transition(list, texture.Get(), sub, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }
    }
};
}

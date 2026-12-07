#pragma once
#include "d3d12_device.h"
#include "color_lut_source.h"
#include "lut_cache_key.h"
#include "immutable_cache.h"
#include <d3dcompiler.h>
#include <cstring>
#include <memory>
#include <iostream>
namespace sw12 {
inline ComPtr<ID3D12RootSignature> make_root(Device& gpu, const D3D12_ROOT_SIGNATURE_DESC& desc) {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &code, &errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    require(hr, "D3D12 root serialization");
    ComPtr<ID3D12RootSignature> result;
    require(gpu.device->CreateRootSignature(0, code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&result)), "D3D12 root signature");
    return result;
}
// The five descriptors never change after construction. The four graphics
// slots match the native ABI, legacy log shaper at 8/9 and quartic at 10/11;
// the compute slot points at the same texture. Every SRV slot may point at it
// because reflection chooses exactly one LUT domain.
struct Lut {
    swcolor::DisplayInfo key;
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT stride = 0;
    bool baked = false;
    Lut(Device& gpu, const swcolor::DisplayInfo& target) : key(target) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
        support.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        require(gpu.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)), "D3D12 LUT format support");
        const auto needed = D3D12_FORMAT_SUPPORT1_TEXTURE3D | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE | D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
        if ((support.Support1 & needed) != needed || !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE))
            throw std::runtime_error("D3D12 adapter cannot sample/store FP16 3D colour LUT");
        D3D12_HEAP_PROPERTIES props{};
        props.Type = D3D12_HEAP_TYPE_DEFAULT;
        props.CreationNodeMask = props.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        desc.Width = desc.Height = desc.DepthOrArraySize = swcolor::lutSize;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        require(gpu.device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&texture)), "D3D12 LUT texture");
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = 5;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        require(gpu.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "D3D12 LUT descriptors");
        stride = gpu.device->GetDescriptorHandleIncrementSize(hd.Type);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = desc.Format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture3D.MipLevels = 1;
        gpu.device->CreateShaderResourceView(texture.Get(), &srv, cpu(0));
        gpu.device->CreateShaderResourceView(texture.Get(), &srv, cpu(1));
        gpu.device->CreateShaderResourceView(texture.Get(), &srv, cpu(2));
        gpu.device->CreateShaderResourceView(texture.Get(), &srv, cpu(3));
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = desc.Format;
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
        uav.Texture3D.WSize = swcolor::lutSize;
        gpu.device->CreateUnorderedAccessView(texture.Get(), nullptr, &uav, cpu(4));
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
    void bind_heap(ID3D12GraphicsCommandList* list) const {
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
    }
};
struct LutBaker {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    explicit LutBaker(Device& gpu) {
        static_assert(sizeof(swcolor::DisplayInfo) == 8 * sizeof(uint32_t));
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        range.NumDescriptors = 1;
        range.BaseShaderRegister = 0;
        D3D12_ROOT_PARAMETER p[2]{};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants.ShaderRegister = 7;
        p[0].Constants.Num32BitValues = 8;
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[1].DescriptorTable = {1, &range};
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 2;
        desc.pParameters = p;
        root = make_root(gpu, desc);
        const auto source = swcolor::lut_baker_source();
        ComPtr<ID3DBlob> code, errors;
        const auto hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        require(hr, "D3D12 LUT compute compilation");
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature = root.Get();
        ps.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        require(gpu.device->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pipeline)), "D3D12 LUT compute pipeline");
    }
    void record(ID3D12GraphicsCommandList* list, const Lut& lut) const {
        lut.bind_heap(list);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        list->SetComputeRoot32BitConstants(0, 8, &lut.key, 0);
        list->SetComputeRootDescriptorTable(1, lut.gpu_handle(4));
        constexpr UINT groups = (swcolor::lutSize + 3) / 4;
        list->Dispatch(groups, groups, groups);
        // The transition orders UAV writes before the subsequent pixel reads.
        transition(list, lut.texture.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
};
// Device-local; all recording and publication occurs on one direct queue.
// A newly allocated LUT is only marked baked after successful submission.
struct LutCache {
    swimmutable::Cache<Lut> textures{4096, 256};
    std::weak_ptr<LutBaker> baker;
    std::shared_ptr<LutBaker> acquire_baker(Device& gpu) {
        if (auto old = baker.lock()) return old;
        auto next = std::make_shared<LutBaker>(gpu);
        baker = next;
        return next;
    }
    std::shared_ptr<Lut> acquire(Device& gpu, const swcolor::DisplayInfo& display, unsigned slot) {
        if (slot < 8 || slot > 11) throw std::runtime_error("Invalid D3D12 colour LUT slot");
        const auto key = swcolor::lut_bake_target(display, slot);
        return textures.get(swcolor::lut_cache_key(key), [&] { return Lut(gpu, key); });
    }
};
}

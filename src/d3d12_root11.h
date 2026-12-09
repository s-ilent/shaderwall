#pragma once
#include "d3d12_device.h"
#include "d3d12_root11_policy.h"
#include <array>
#include <iostream>
namespace sw12 {
using SerializeRoot11 = HRESULT(WINAPI*)(const D3D12_VERSIONED_ROOT_SIGNATURE_DESC*, ID3DBlob**, ID3DBlob**);
inline SerializeRoot11 root11_serializer() noexcept {
    // Preserve the old import floor; d3d12.dll is already loaded by Device.
    auto module = GetModuleHandleW(L"d3d12.dll");
    return module ? reinterpret_cast<SerializeRoot11>(GetProcAddress(module, "D3D12SerializeVersionedRootSignature")) : nullptr;
}
inline bool root11_supported(Device& gpu) noexcept {
    D3D12_FEATURE_DATA_ROOT_SIGNATURE feature{D3D_ROOT_SIGNATURE_VERSION_1_1};
    return SUCCEEDED(gpu.device->CheckFeatureSupport(D3D12_FEATURE_ROOT_SIGNATURE, &feature, sizeof(feature))) && feature.HighestVersion >= D3D_ROOT_SIGNATURE_VERSION_1_1;
}
inline D3D12_DESCRIPTOR_RANGE_FLAGS wallpaper_range_flags(WallpaperRoot root, bool sampler) noexcept {
    const auto policy = wallpaper_range_policy(root, sampler);
    unsigned flags = policy.descriptorsVolatile ? D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE : 0;
    if (policy.data == RootData::Volatile) flags |= D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
    if (policy.data == RootData::WhileExecuting) flags |= D3D12_DESCRIPTOR_RANGE_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE;
    return static_cast<D3D12_DESCRIPTOR_RANGE_FLAGS>(flags);
}
// The original root describes register locations and table layout. Convert it
// without changing ordering or the PSO ABI. Bounded storage: two tables at
// most, three ranges total. Unexpected new root layouts fail explicitly.
struct WallpaperRoot11 {
    std::array<D3D12_ROOT_PARAMETER1, 8> params{};
    std::array<D3D12_DESCRIPTOR_RANGE1, 3> ranges{};
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
    WallpaperRoot11(const D3D12_ROOT_SIGNATURE_DESC& src, WallpaperRoot kind) {
        if (src.NumParameters && !src.pParameters) throw std::logic_error("Missing wallpaper root parameters");
        UINT cbvs = 6;
        if (kind == WallpaperRoot::Single) {
            // The LUT root carries the four static samplers of the quartic shaper
            // (s8..s11). A non-LUT root carries none. Any other count is a layout
            // this converter does not know.
            if (src.NumParameters > 7 || (src.NumStaticSamplers != 0 && src.NumStaticSamplers != 4))
                throw std::logic_error("Unexpected single root parameter count");
            const UINT tables = src.NumStaticSamplers ? 1u : 0u;
            if (src.NumParameters < tables || src.NumParameters - tables > 6)
                throw std::logic_error("Unexpected single root table count");
            cbvs = src.NumParameters - tables;
        } else if (src.NumParameters != 8) {
            throw std::logic_error("Unexpected graph root parameter count");
        }
        UINT used = 0;
        for (UINT i = 0; i < src.NumParameters; ++i) {
            const auto& old = src.pParameters[i];
            auto& p = params[i];
            p.ParameterType = old.ParameterType;
            p.ShaderVisibility = old.ShaderVisibility;
            if (i < cbvs) {
                if (old.ParameterType != D3D12_ROOT_PARAMETER_TYPE_CBV || wallpaper_cbv_policy() != RootData::WhileExecuting)
                    throw std::logic_error("Unexpected wallpaper root CBV");
                p.Descriptor = {old.Descriptor.ShaderRegister, old.Descriptor.RegisterSpace, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE};
            } else {
                if (old.ParameterType != D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE || !old.DescriptorTable.pDescriptorRanges ||
                    !old.DescriptorTable.NumDescriptorRanges || old.DescriptorTable.NumDescriptorRanges > ranges.size() - used)
                    throw std::logic_error("Unexpected wallpaper descriptor table");
                p.DescriptorTable = {old.DescriptorTable.NumDescriptorRanges, ranges.data() + used};
                for (UINT j = 0; j < old.DescriptorTable.NumDescriptorRanges; ++j) {
                    const auto& r = old.DescriptorTable.pDescriptorRanges[j];
                    const bool sampler = r.RangeType == D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
                    if (r.RangeType != D3D12_DESCRIPTOR_RANGE_TYPE_SRV && !(kind == WallpaperRoot::Graph && sampler))
                        throw std::logic_error("Unexpected wallpaper descriptor range");
                    ranges[used++] = {r.RangeType, r.NumDescriptors, r.BaseShaderRegister, r.RegisterSpace,
                        wallpaper_range_flags(kind, sampler), r.OffsetInDescriptorsFromTableStart};
                }
            }
        }
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        versioned.Desc_1_1 = {src.NumParameters, params.data(), src.NumStaticSamplers, src.pStaticSamplers, src.Flags};
    }
    WallpaperRoot11(const WallpaperRoot11&) = delete;
    WallpaperRoot11& operator=(const WallpaperRoot11&) = delete;
};
// Return false only for an explicitly disabled or unsupported mode. Once the
// 1.1 path is selected, serialization/creation failure is a real error.
inline bool try_wallpaper_root11(Device& gpu, const D3D12_ROOT_SIGNATURE_DESC& src, WallpaperRoot kind, ComPtr<ID3D12RootSignature>& out) {
    if (!gpu.wallpaperRoot11Requested) return false;
    const auto serialize = root11_serializer();
    if (!use_root11(true, serialize != nullptr, root11_supported(gpu))) {
        std::cout << "D3D12 wallpaper root signature 1.0 (1.1 unavailable)\n";
        return false;
    }
    WallpaperRoot11 desc(src, kind);
    ComPtr<ID3DBlob> code, errors;
    const auto hr = serialize(&desc.versioned, code.GetAddressOf(), errors.GetAddressOf());
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    require(hr, "D3D12 wallpaper root 1.1 serialization");
    require(gpu.device->CreateRootSignature(0, code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&out)), "D3D12 wallpaper root 1.1 creation");
    std::cout << "D3D12 wallpaper root signature 1.1 (" << (kind == WallpaperRoot::Single ? "single" : "graph") << ")\n";
    return true;
}
}

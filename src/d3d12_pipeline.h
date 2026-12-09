#pragma once
#include "d3d12_dxil.h"
#include "d3d12_lut.h"
#include <climits>
namespace sw12 {
inline std::string compile_bytes(const std::string& source, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    const auto hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target,
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    require(hr, "D3D12 shader compile");
    return {static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()};
}
inline ComPtr<ID3D12PipelineState> single_pipeline(Device& gpu, ID3D12RootSignature* root, const std::string& vs, const std::string& ps, DXGI_FORMAT fmt) {
    require_dxil(vs, "vertex");
    require_dxil(ps, "pixel");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root;
    p.VS = {vs.data(), vs.size()};
    p.PS = {ps.data(), ps.size()};
    auto& rt = p.BlendState.RenderTarget[0];
    rt.SrcBlend = rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D12_BLEND_ZERO;
    rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.DepthStencilState.FrontFace = p.DepthStencilState.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = 1;
    p.RTVFormats[0] = fmt;
    p.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> result;
    require(gpu.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&result)), "D3D12 native pipeline");
    return result;
}
}

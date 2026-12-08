#pragma once
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "static_policy.h"
#include "shader_compiler.h"
#include "package.h"
namespace swstatic {
// Conservative classification: a reflected variable marked USED is considered used in its
// entirety. Missing reflection, unexpected resources or malformed metadata are not static.
// Textures/samplers are immutable only when the caller owns and validates a graph's inputs.
inline bool is_static(const void* code, size_t bytes, bool graph = false, bool validatedParameters = false) noexcept {
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> ref;
    if (!has_rdef(code, bytes) || FAILED(swcompile::reflect(code, bytes, IID_ID3D11ShaderReflection, reinterpret_cast<void**>(ref.GetAddressOf())))) return false;
    D3D11_SHADER_DESC desc{};
    if (FAILED(ref->GetDesc(&desc)) || D3D11_SHVER_GET_TYPE(desc.Version) != D3D11_SHVER_PIXEL_SHADER) return false;
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(ref->GetResourceBindingDesc(i, &bind)) || bind.BindCount != 1) return false;
        // The host owns the colour LUT in every case: it is immutable for a
        // given target and the latch is invalidated when the target changes. The
        // HDR footer binds it at t10/s10 for Rec.709 and t11/s11 for a wide
        // gamut, so the whole 8-11 range is a host resource, not a dependency of
        // the artwork. Accepting only 8-9 misclassified every HDR-authored
        // shader as continuous.
        if ((bind.BindPoint >= 8 && bind.BindPoint <= 11) && (bind.Type == D3D_SIT_SAMPLER || (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D))) continue;
        if (graph && (bind.Type == D3D_SIT_TEXTURE || bind.Type == D3D_SIT_SAMPLER) && bind.BindPoint >= 3 && bind.BindPoint <= 6) continue;
        const bool parameters = validatedParameters && bind.BindPoint == 3;
        if (bind.Type != D3D_SIT_CBUFFER || !bind.Name || (!parameters && bind.BindPoint != 0 && bind.BindPoint != 7 && (!graph || bind.BindPoint != 2))) return false;
        auto* cb = ref->GetConstantBufferByName(bind.Name);
        D3D11_SHADER_BUFFER_DESC buffer{};
        if (!cb || FAILED(cb->GetDesc(&buffer)) || buffer.Type != D3D_CT_CBUFFER || buffer.Size > (parameters ? 256u : bind.BindPoint == 2 ? 80u
                                                                                                                                           : 32u) ||
            !buffer.Variables) return false;
        bool anyUsed = false;
        for (UINT j = 0; j < buffer.Variables; ++j) {
            auto* var = cb->GetVariableByIndex(j);
            D3D11_SHADER_VARIABLE_DESC v{};
            if (!var || FAILED(var->GetDesc(&v)) || !v.Size || v.StartOffset >= buffer.Size || v.Size > buffer.Size - v.StartOffset) return false;
            if (v.uFlags & D3D_SVF_USED) {
                anyUsed = true;
                // b3 is validated against its schema before classification and
                // explicit edits rearm the latch. Cursor b4 remains dynamic.
                if (!parameters && !immutable_range(bind.BindPoint, v.StartOffset, v.Size)) return false;
            }
        }
        // A bound buffer with no reported used variables is ambiguous. Do not optimise it.
        if (!anyUsed) return false;
    }
    return true;
}
inline bool package_static(const swp::Package& package, bool validatedParameters = false) noexcept {
    if (package.passes.empty()) return false;
    for (const auto& pass : package.passes) {
        if (!is_static(pass.code.data(), pass.code.size(), true, validatedParameters)) return false;
        for (const auto& ch : pass.channels)
            if (ch.kind == 1 && history_edge(pass.id, ch.index)) return false;
    }
    return true;
}
}

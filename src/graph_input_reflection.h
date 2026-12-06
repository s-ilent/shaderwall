#pragma once
#include <d3d11shader.h>
#include "graph_inputs_policy.h"
namespace swparam {
inline void inspect_packed(ID3D11ShaderReflectionConstantBuffer* cb, const D3D11_SHADER_BUFFER_DESC& desc, unsigned slot, const Schema& schema) {
    const bool params = slot == parameterSlot;
    const size_t limit = params ? schema.parameters.size() * sizeof(Slot) : schema.cursor ? sizeof(Cursor)
                                                                                          : 0;
    if (!cb || !limit || desc.Type != D3D_CT_CBUFFER || !desc.Name || std::string_view(desc.Name) != (params ? "SWParameters" : "SWCursor") || !desc.Variables || !desc.Size || desc.Size > limit || desc.Size % 16 || desc.Variables > limit / 16) throw std::runtime_error("Packed graph input buffer ABI mismatch");
    std::array<bool, maxParams> seen{};
    bool used = false;
    for (UINT i = 0; i < desc.Variables; ++i) {
        auto* var = cb->GetVariableByIndex(i);
        D3D11_SHADER_VARIABLE_DESC v{};
        D3D11_SHADER_TYPE_DESC t{};
        if (!var || FAILED(var->GetDesc(&v)) || !v.Name || !var->GetType() || FAILED(var->GetType()->GetDesc(&t))) throw std::runtime_error("Packed graph input reflection failed");
        if (v.Size != 16 || v.StartOffset >= desc.Size || v.Size > desc.Size - v.StartOffset || !packed_field(schema, slot, v.Name, v.StartOffset) || t.Type != D3D_SVT_UINT || t.Class != D3D_SVC_VECTOR || t.Rows != 1 || t.Columns != 4 || t.Elements || t.Members || seen[v.StartOffset / 16]) throw std::runtime_error("Packed graph input field ABI mismatch");
        seen[v.StartOffset / 16] = true;
        used |= (v.uFlags & D3D_SVF_USED) != 0;
    }
    if (!used) throw std::runtime_error("Ambiguous packed graph input reflection");
}
}

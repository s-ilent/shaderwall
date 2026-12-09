#pragma once
#include "dxc_runtime.h"
#include "render_graph.h"
#include "static_policy.h"
namespace swdxc {
// Normalize DXIL reflection into the same binding flags used by DXBC graphs.
// Keep static classification conservative: a used aggregate counts as wholly used.
struct Inspection {
    swgraph::Binding binding;
    bool immutable = true;
    unsigned model = 0;
    UINT64 requiredFlags = 0;
    bool animation = false; // Reflected b5, the host animation timing block.
    bool frame = false;     // Reflected b0, including graph callers.
};
inline void require_supported(const Inspection& r, ID3D12Device* device) {
    const auto caps = capabilities(device);
    if (r.model < 0x60 || r.model > caps.shaderModel) throw std::runtime_error("DXIL shader model exceeds adapter support");
    if ((r.requiredFlags & D3D_SHADER_REQUIRES_WAVE_OPS) && !caps.waves()) throw std::runtime_error("DXIL requires unsupported wave operations");
    if ((r.requiredFlags & D3D_SHADER_REQUIRES_NATIVE_16BIT_OPS) && !caps.fp16()) throw std::runtime_error("DXIL requires unsupported native 16-bit operations");
}
inline bool exposure_member(ID3D12ShaderReflectionType* type, const char* name, UINT offset, unsigned depth = 0) {
    D3D12_SHADER_TYPE_DESC t{};
    if (!type || depth > 8 || FAILED(type->GetDesc(&t)) || t.Elements || offset > 28) return false;
    if (offset == 28 && name && std::string_view(name) == "_wallpaperExposureBits" && t.Class == D3D_SVC_SCALAR && t.Type == D3D_SVT_UINT && t.Rows == 1 && t.Columns == 1) return true;
    if (t.Class != D3D_SVC_STRUCT) return false;
    for (UINT i = 0; i < t.Members; ++i) {
        auto* sub = type->GetMemberTypeByIndex(i);
        D3D12_SHADER_TYPE_DESC s{};
        if (sub && SUCCEEDED(sub->GetDesc(&s)) && s.Offset <= 28 - offset && exposure_member(sub, type->GetMemberTypeName(i), offset + s.Offset, depth + 1)) return true;
    }
    return false;
}
inline void validate_input(ID3D12ShaderReflectionConstantBuffer* cb, const D3D12_SHADER_BUFFER_DESC& d, unsigned slot, const swparam::Schema* schema, bool graph) {
    const bool params = slot == swparam::parameterSlot;
    const size_t limit = !schema ? 0 : params ? schema->parameters.size() * sizeof(swparam::Slot)
        : schema->cursor                      ? sizeof(swparam::Cursor)
                                              : 0;
    if (!limit || !d.Name || std::string_view(d.Name) != (params ? "SWParameters" : "SWCursor") || !d.Size || d.Size > limit || (graph && d.Size % 16) || !d.Variables || d.Variables > (graph ? limit / 16 : params ? schema->parameters.size()
                                                                                                                                                                                                                     : 3)) throw std::runtime_error("DXIL input buffer ABI mismatch");
    std::array<bool, swparam::maxParams> seen{};
    bool used = false;
    for (UINT i = 0; i < d.Variables; ++i) {
        auto* v = cb->GetVariableByIndex(i);
        D3D12_SHADER_VARIABLE_DESC a{};
        D3D12_SHADER_TYPE_DESC t{};
        if (!v || FAILED(v->GetDesc(&a)) || !a.Name || !v->GetType() || FAILED(v->GetType()->GetDesc(&t)) || !a.Size || a.StartOffset >= d.Size || a.Size > d.Size - a.StartOffset) throw std::runtime_error("DXIL input reflection invalid");
        UINT offset = 0, columns = 1, index = 0;
        D3D_SHADER_VARIABLE_TYPE type = D3D_SVT_UINT;
        if (graph) {
            if (!swparam::packed_field(*schema, slot, a.Name, a.StartOffset)) throw std::runtime_error("DXIL packed input field mismatch");
            offset = a.StartOffset;
            index = offset / 16;
            columns = 4;
        } else if (params) {
            while (index < schema->parameters.size() && "swParam_" + schema->parameters[index].key != a.Name) ++index;
            if (index == schema->parameters.size()) throw std::runtime_error("Unknown DXIL parameter");
            offset = index * 16;
            const auto kind = schema->parameters[index].kind;
            type = kind == swparam::Kind::Float || kind == swparam::Kind::Color ? D3D_SVT_FLOAT : kind == swparam::Kind::Bool ? D3D_SVT_UINT
                                                                                                                              : D3D_SVT_INT;
            columns = kind == swparam::Kind::Color ? 3u : 1u;
        } else if (std::string_view(a.Name) == "iCursor") {
            type = D3D_SVT_FLOAT;
            columns = 2;
        } else if (std::string_view(a.Name) == "iCursorValid") {
            offset = 8;
            index = 1;
        } else if (std::string_view(a.Name) == "iCursorButtons") {
            offset = 12;
            index = 2;
        } else
            throw std::runtime_error("Unknown DXIL cursor field");
        if (index >= seen.size() || seen[index] || a.StartOffset != offset || a.Size != columns * 4 || t.Type != type || t.Class != (columns == 1 ? D3D_SVC_SCALAR : D3D_SVC_VECTOR) || t.Rows != 1 || t.Columns != columns || t.Elements || t.Members) throw std::runtime_error("DXIL input field ABI mismatch");
        seen[index] = true;
        used |= (a.uFlags & D3D_SVF_USED) != 0;
    }
    if (!used) throw std::runtime_error("Ambiguous DXIL input reflection");
}
inline Inspection inspect(std::string_view code, const swparam::Schema* schema = nullptr, const swp::Pass* pass = nullptr) {
    auto ref = runtime().reflect(code);
    D3D12_SHADER_DESC d{};
    require(ref->GetDesc(&d), "DXIL shader description");
    if ((d.Version >> 16) != 0) throw std::runtime_error("Expected DXIL pixel shader");
    Inspection result;
    result.model = d.Version & 0xffu;
    result.requiredFlags = ref->GetRequiresFlags();
    auto& b = result.binding;
    unsigned lutTexture = 0, lutSampler = 0;
    for (UINT i = 0; i < d.BoundResources; ++i) {
        D3D12_SHADER_INPUT_BIND_DESC r{};
        require(ref->GetResourceBindingDesc(i, &r), "DXIL binding");
        if (r.BindCount != 1 || r.Space != 0 || !r.Name) throw std::runtime_error("DXIL resource arrays and nonzero register spaces unsupported");
        const auto slot = r.BindPoint;
        if (r.Type == D3D_SIT_TEXTURE || r.Type == D3D_SIT_SAMPLER) {
            // Only the explicit host LUT pair is accepted, and only on the final
            // pass of a graph (or a single-pass shader), where the presentation
            // footer binds it. The legacy logarithmic LUTs and a wide register
            // range are deliberately not accepted: a stray texture there is an
            // artwork dependency, not a host resource.
            if ((!pass || pass->id == 4) && swstatic::host_lut_slot(slot)) {
                if (r.Type == D3D_SIT_TEXTURE && r.Dimension == D3D_SRV_DIMENSION_TEXTURE3D && !lutTexture) {
                    lutTexture = slot;
                    continue;
                }
                if (r.Type == D3D_SIT_SAMPLER && !lutSampler) {
                    lutSampler = slot;
                    continue;
                }
            }
            if (!pass || slot < 3 || slot > 6 || !pass->channels[slot - 3].kind) throw std::runtime_error("DXIL channel binding mismatch");
            const auto expected = pass->channels[slot - 3].kind == 3 ? D3D_SRV_DIMENSION_TEXTURECUBE : D3D_SRV_DIMENSION_TEXTURE2D;
            if (r.Type == D3D_SIT_TEXTURE && r.Dimension != expected) throw std::runtime_error("DXIL channel dimension mismatch");
            continue;
        }
        if (r.Type != D3D_SIT_CBUFFER) throw std::runtime_error("Unsupported DXIL resource binding");
        auto* cb = ref->GetConstantBufferByName(r.Name);
        D3D12_SHADER_BUFFER_DESC desc{};
        if (!cb || FAILED(cb->GetDesc(&desc)) || desc.Type != D3D_CT_CBUFFER || !desc.Size || !desc.Variables) throw std::runtime_error("DXIL CB reflection invalid");
        const bool parameter = slot == 3;
        if (parameter || slot == 4) {
            validate_input(cb, desc, slot, schema, pass != nullptr);
            b.parameters |= parameter;
            b.cursor |= slot == 4;
        } else if (slot == 5) {
            // The host animation block: two floats and padding, written by the
            // renderer. Like the DXBC inspector, accept it by size only; the
            // artwork never supplies its own layout. It is host-owned, so the
            // immutable-range policy already treats its fields as static.
            if (desc.Size % 16 || desc.Size > 16u) throw std::runtime_error("DXIL animation block ABI mismatch");
            result.animation = true;
        } else {
            if ((slot > 1 && slot != 7 && (!pass || slot != 2)) || desc.Size > (slot == 1 ? 16u : slot == 2 ? 80u
                                                                                                            : 32u)) throw std::runtime_error("DXIL CB ABI mismatch");
            result.frame |= slot == 0;
            b.date |= slot == 1;
            b.channels |= slot == 2;
            b.display |= slot == 7;
        }
        bool used = false;
        for (UINT j = 0; j < desc.Variables; ++j) {
            auto* var = cb->GetVariableByIndex(j);
            D3D12_SHADER_VARIABLE_DESC v{};
            if (!var || FAILED(var->GetDesc(&v)) || !v.Size || v.StartOffset >= desc.Size || v.Size > desc.Size - v.StartOffset) throw std::runtime_error("DXIL CB variable invalid");
            if (v.uFlags & D3D_SVF_USED) {
                used = true;
                if (!parameter && !swstatic::immutable_range(slot, v.StartOffset, v.Size)) result.immutable = false;
                if (slot == 7 && desc.Size == 32 && (!pass || pass->id == 4) && exposure_member(var->GetType(), v.Name, v.StartOffset)) b.exposure = true;
            }
        }
        if (!used) result.immutable = false;
    }
    if (lutTexture != lutSampler || (lutTexture && !b.display)) throw std::runtime_error("Incomplete DXIL LUT binding");
    b.lut = lutTexture != 0;
    b.lutSlot = lutTexture;
    if (pass)
        for (const auto& ch : pass->channels)
            if (ch.kind == 1 && ch.index >= pass->id) result.immutable = false;
    return result;
}
}

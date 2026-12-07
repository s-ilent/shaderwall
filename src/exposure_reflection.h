#pragma once
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <string>
#include <string_view>
#include "shader_compiler.h"
namespace swexposure {
// Both FXC native and SPIRV-Cross generated HLSL use a struct member in b7.
// Check the named scalar, not just the size of the legacy-compatible buffer.
inline bool member(ID3D11ShaderReflectionType* type, const char* name, UINT offset, unsigned depth = 0) {
    D3D11_SHADER_TYPE_DESC t{};
    if (!type || depth > 8 || FAILED(type->GetDesc(&t)) || t.Elements) return false;
    if (offset == 28 && name && std::string_view(name) == "_wallpaperExposureBits" && t.Class == D3D_SVC_SCALAR && t.Type == D3D_SVT_UINT && t.Rows == 1 && t.Columns == 1) return true;
    if (t.Class != D3D_SVC_STRUCT || offset > 28) return false;
    for (UINT i = 0; i < t.Members; ++i) {
        auto* sub = type->GetMemberTypeByIndex(i);
        D3D11_SHADER_TYPE_DESC s{};
        if (sub && SUCCEEDED(sub->GetDesc(&s)) && s.Offset <= 28 - offset && member(sub, type->GetMemberTypeName(i), offset + s.Offset, depth + 1)) return true;
    }
    return false;
}
inline bool reflected(ID3D11ShaderReflectionConstantBuffer* cb, const D3D11_SHADER_BUFFER_DESC& desc) {
    if (!cb || desc.Size != 32 || desc.Type != D3D_CT_CBUFFER) return false;
    for (UINT i = 0; i < desc.Variables; ++i) {
        auto* var = cb->GetVariableByIndex(i);
        D3D11_SHADER_VARIABLE_DESC v{};
        if (var && SUCCEEDED(var->GetDesc(&v)) && (v.uFlags & D3D_SVF_USED) && member(var->GetType(), v.Name, v.StartOffset)) return true;
    }
    return false;
}
inline bool reflected_bytecode(const std::string& bytes) {
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> ref;
    if (FAILED(swcompile::reflect(bytes.data(), bytes.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(ref.GetAddressOf())))) return false;
    D3D11_SHADER_DESC desc{};
    if (FAILED(ref->GetDesc(&desc))) return false;
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC binding{};
        if (SUCCEEDED(ref->GetResourceBindingDesc(i, &binding)) && binding.Type == D3D_SIT_CBUFFER && binding.BindPoint == 7 && binding.BindCount == 1 && binding.Name) {
            auto* cb = ref->GetConstantBufferByName(binding.Name);
            D3D11_SHADER_BUFFER_DESC b{};
            return cb && SUCCEEDED(cb->GetDesc(&b)) && reflected(cb, b);
        }
    }
    return false;
}
}

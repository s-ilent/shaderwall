#pragma once
#include "shader_parameters.h"
#include <d3d11.h>
#include <wrl/client.h>
namespace swparam {
struct NativeInputs {
    Schema schema;
    std::vector<Slot> values;
    Cursor cursor{};
    Microsoft::WRL::ComPtr<ID3D11Buffer> parameters, cursorBuffer;
    static Microsoft::WRL::ComPtr<ID3D11Buffer> buffer(ID3D11Device* dev, UINT size, const void* initial) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = size;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = initial;
        Microsoft::WRL::ComPtr<ID3D11Buffer> result;
        if (FAILED(dev->CreateBuffer(&desc, &data, &result))) throw std::runtime_error("Cannot create shader input constants");
        return result;
    }
    NativeInputs() = default;
    NativeInputs(ID3D11Device* dev, Schema declared, bool useParameters, bool useCursor) : schema(std::move(declared)), values(defaults(schema)) {
        if (useParameters) parameters = buffer(dev, static_cast<UINT>(values.size() * sizeof(Slot)), values.data());
        if (useCursor) cursorBuffer = buffer(dev, static_cast<UINT>(sizeof(Cursor)), &cursor);
    }
    bool set_parameters(ID3D11DeviceContext* ctx, const Overrides& overrides) {
        return apply_packed(ctx, pack_overrides(schema, overrides));
    }
    bool apply_packed(ID3D11DeviceContext* ctx, std::vector<Slot> next) {
        bool changed = next.size() != values.size();
        for (size_t i = 0; !changed && i < next.size(); ++i) changed = next[i].words != values[i].words;
        if (!changed) return false;
        if (parameters) ctx->UpdateSubresource(parameters.Get(), 0, nullptr, next.data(), 0, 0);
        values.swap(next);
        return true;
    }
    void set_cursor(ID3D11DeviceContext* ctx, Cursor next) {
        if (!cursorBuffer) return;
        if (next.valid != 1 || !std::isfinite(next.x) || !std::isfinite(next.y) || next.x < 0 || next.y < 0) next = {};
        next.buttons &= 7u;
        if (next.x == cursor.x && next.y == cursor.y && next.valid == cursor.valid && next.buttons == cursor.buttons) return;
        ctx->UpdateSubresource(cursorBuffer.Get(), 0, nullptr, &next, 0, 0);
        cursor = next;
    }
    void bind(ID3D11DeviceContext* ctx) const {
        if (parameters) {
            auto* b = parameters.Get();
            ctx->PSSetConstantBuffers(parameterSlot, 1, &b);
        }
        if (cursorBuffer) {
            auto* b = cursorBuffer.Get();
            ctx->PSSetConstantBuffers(cursorSlot, 1, &b);
        }
    }
    // Release context ownership after submission; a different output or graph
    // may use the same immediate context. Legacy shaders incur no extra binds.
    void unbind(ID3D11DeviceContext* ctx) const {
        ID3D11Buffer* empty = nullptr;
        if (parameters) ctx->PSSetConstantBuffers(parameterSlot, 1, &empty);
        if (cursorBuffer) ctx->PSSetConstantBuffers(cursorSlot, 1, &empty);
    }
};
}

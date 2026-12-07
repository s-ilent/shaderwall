#pragma once
// Only included by the explicit DXC experiment. No compiler DLL import library.
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <wrl/client.h>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>
// The pinned dxcapi.h publishes each interface as __declspec(uuid()), which the
// mingw toolchain ignores, and mingw resolves __uuidof through __CRT_UUID_DECL.
// Declare the interfaces the way the header's own non-Windows WinAdapter does, then
// give each IID the pinned header's CROSS_PLATFORM_UUIDOF value: a pin change that
// renames an interface surfaces here rather than as a silently different IID.
// MSVC keeps the header's own __declspec(uuid()) path, which its __uuidof needs.
#ifdef __MINGW32__
#ifndef CROSS_PLATFORM_UUIDOF
#define CROSS_PLATFORM_UUIDOF(interface, spec) struct interface;
#endif
#endif
#include "../third_party/dxc/inc/dxcapi.h"
#ifdef __MINGW32__
__CRT_UUID_DECL(IDxcBlob, 0x8BA5FB08, 0x5195, 0x40E2, 0xAC, 0x58, 0x0D, 0x98, 0x9C, 0x3A, 0x01, 0x02)
__CRT_UUID_DECL(IDxcUtils, 0x4605C4CB, 0x2019, 0x492A, 0xAD, 0xA4, 0x65, 0xF2, 0x0B, 0xB7, 0xD6, 0x7F)
__CRT_UUID_DECL(IDxcResult, 0x58346CDA, 0xDDE7, 0x4497, 0x94, 0x61, 0x6F, 0x87, 0xAF, 0x5E, 0x06, 0x59)
__CRT_UUID_DECL(IDxcCompiler3, 0x228B4687, 0x5A6A, 0x4730, 0x90, 0x0C, 0x97, 0x02, 0xB2, 0x20, 0x3F, 0x54)
__CRT_UUID_DECL(IDxcValidator, 0xA6E82BD2, 0x1FD7, 0x4826, 0x98, 0x11, 0x28, 0x57, 0xE7, 0x97, 0xF4, 0x9A)
__CRT_UUID_DECL(IDxcContainerReflection, 0xD2C21B26, 0x8350, 0x4BDC, 0x97, 0x6A, 0x33, 0x1C, 0xE6, 0xF4, 0xC5, 0x4C)
#endif
// The mingw d3d12shader.h this target compiles against omits the named bits of
// D3D12_SHADER_DESC::RequiredFeatureFlags / ID3D12ShaderReflection::GetRequiresFlags.
// These are the values published by the pinned SDK header
// (third_party/dxc/inc/d3d12shader.h); the reflection check compares against them.
#ifndef D3D_SHADER_REQUIRES_WAVE_OPS
#define D3D_SHADER_REQUIRES_WAVE_OPS 0x00004000
#endif
#ifndef D3D_SHADER_REQUIRES_NATIVE_16BIT_OPS
#define D3D_SHADER_REQUIRES_NATIVE_16BIT_OPS 0x00040000
#endif
#include "dxc_policy.h"
#include "shader_container.h"
namespace swdxc {
using Microsoft::WRL::ComPtr;
inline void require(HRESULT hr, const char* where) {
    if (FAILED(hr)) throw std::runtime_error(std::string(where) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr)));
}
inline std::filesystem::path module_path(HMODULE module) {
    std::vector<wchar_t> path(32768);
    const DWORD n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) throw std::runtime_error("Cannot locate DXC module");
    return std::filesystem::path(std::wstring(path.data(), n));
}
struct Module {
    HMODULE value = nullptr;
    explicit Module(const std::filesystem::path& path) {
        if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("Pinned DXC DLL missing beside executable: " + path.u8string());
        if (auto loaded = GetModuleHandleW(path.filename().c_str()))
            if (!std::filesystem::equivalent(module_path(loaded), path)) throw std::runtime_error("Conflicting DXC DLL already loaded");
        value = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!value) throw std::runtime_error("Cannot load pinned DXC DLL: " + path.u8string() + " Win32 " + std::to_string(GetLastError()));
        try {
            if (!std::filesystem::equivalent(module_path(value), path)) throw std::runtime_error("DXC module resolved outside pinned directory");
        } catch (...) {
            FreeLibrary(value);
            value = nullptr;
            throw;
        }
    }
    ~Module() {
        if (value) FreeLibrary(value);
    }
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
};
class Runtime {
    // Load validator first, so the compiler resolves its sibling instead of an SDK copy.
    Module validatorModule, compilerModule;
    using Factory = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
    Factory create;
    ComPtr<IDxcUtils> utils;
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcValidator> validator;
    // Hover compilation is on a worker; do not share mutable DXC calls concurrently.
    std::recursive_mutex calls;
    template <class T>
    ComPtr<T> make(REFCLSID cls) {
        ComPtr<T> p;
        require(create(cls, __uuidof(T), reinterpret_cast<void**>(p.GetAddressOf())), "DXC create interface");
        return p;
    }
    static std::string messages(IDxcOperationResult* result) {
        ComPtr<IDxcBlobEncoding> errors;
        if (FAILED(result->GetErrorBuffer(&errors)) || !errors || !errors->GetBufferSize()) return {};
        return {static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()};
    }
    static void status(IDxcOperationResult* result, const char* operation) {
        HRESULT hr = E_FAIL;
        require(result->GetStatus(&hr), "DXC result status");
        if (FAILED(hr)) throw std::runtime_error(std::string(operation) + ": " + messages(result));
    }
    ComPtr<IDxcBlobEncoding> blob(std::string_view bytes) {
        if (bytes.empty() || bytes.size() > UINT32_MAX) throw std::runtime_error("DXC blob size invalid");
        ComPtr<IDxcBlobEncoding> b;
        require(utils->CreateBlob(bytes.data(), static_cast<UINT32>(bytes.size()), DXC_CP_ACP, &b), "DXC blob");
        return b;
    }

  public:
    explicit Runtime(const std::filesystem::path& dir) : validatorModule(dir / L"dxil.dll"), compilerModule(dir / L"dxcompiler.dll"),
                                                         create(reinterpret_cast<Factory>(GetProcAddress(compilerModule.value, "DxcCreateInstance"))) {
        if (!create) throw std::runtime_error("DXC factory export missing");
        utils = make<IDxcUtils>(CLSID_DxcUtils);
        compiler = make<IDxcCompiler3>(CLSID_DxcCompiler);
        auto createValidator = reinterpret_cast<Factory>(GetProcAddress(validatorModule.value, "DxcCreateInstance"));
        if (!createValidator) throw std::runtime_error("DXIL validator factory export missing");
        require(createValidator(CLSID_DxcValidator, IID_PPV_ARGS(&validator)), "External DXIL validator");
    }
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    void validate(std::string_view code) {
        const std::lock_guard<std::recursive_mutex> lock(calls);
        if (swshader::container(code) != swshader::Container::Dxil) throw std::runtime_error("Expected DXIL container");
        auto data = blob(code);
        ComPtr<IDxcOperationResult> result;
        require(validator->Validate(data.Get(), 0, &result), "DXIL validate");
        status(result.Get(), "DXIL validation");
    }
    std::string compile(const std::string& source, std::string_view target, const std::wstring& entry = L"main", HRESULT* reflectionProbe = nullptr) {
        const std::lock_guard<std::recursive_mutex> lock(calls);
        if (!profile(target) || entry.empty()) throw std::runtime_error("Unsupported DXC target");
        const std::wstring wide(target.begin(), target.end());
        // No include handler: only host-wrapped, self-contained source is allowed.
        // No -Vd, -Qstrip_reflect, native16 or experimental SM switches.
        const wchar_t* args[]{L"-E", entry.c_str(), L"-T", wide.c_str(), L"-HV", L"2018", L"-Ges", L"-O3"};
        const DxcBuffer input{source.data(), source.size(), DXC_CP_UTF8};
        ComPtr<IDxcResult> result;
        require(compiler->Compile(&input, args, static_cast<UINT32>(std::size(args)), nullptr, IID_PPV_ARGS(&result)), "DXC compile");
        status(result.Get(), "DXC compilation");
        const auto warning = messages(result.Get());
        if (!warning.empty()) std::cerr << warning << '\n';
        if (reflectionProbe) {
            ComPtr<IDxcBlob> reflection;
            *reflectionProbe = result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr);
            if (SUCCEEDED(*reflectionProbe) && reflection) {
                const DxcBuffer inputReflection{reflection->GetBufferPointer(), reflection->GetBufferSize(), DXC_CP_ACP};
                ComPtr<ID3D12ShaderReflection> reflectionInterface;
                *reflectionProbe = utils->CreateReflection(&inputReflection, IID_PPV_ARGS(&reflectionInterface));
            }
        }
        ComPtr<IDxcBlob> object;
        require(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr), "DXC object output");
        if (!object || !object->GetBufferSize() || object->GetBufferSize() > 8u * 1024u * 1024u) throw std::runtime_error("Invalid DXC object size");
        std::string bytes(static_cast<const char*>(object->GetBufferPointer()), object->GetBufferSize());
        validate(bytes);
        // A validated container still must pass PSO creation on the selected adapter.
        return bytes;
    }
    struct Reflected {
        ComPtr<IDxcBlobEncoding> data;
        ComPtr<IDxcContainerReflection> container;
        ComPtr<ID3D12ShaderReflection> reflection;
        ID3D12ShaderReflection* operator->() const noexcept { return reflection.Get(); }
    };
    Reflected reflect(std::string_view bytes) {
        const std::lock_guard<std::recursive_mutex> lock(calls);
        validate(bytes);
        auto data = blob(bytes);
        auto container = make<IDxcContainerReflection>(CLSID_DxcContainerReflection);
        require(container->Load(data.Get()), "DXIL reflection load");
        UINT32 index = 0;
        constexpr UINT32 dxil = 0x4c495844u;
        require(container->FindFirstPartKind(dxil, &index), "DXIL reflection part");
        ComPtr<ID3D12ShaderReflection> ref;
        require(container->GetPartReflection(index, IID_PPV_ARGS(&ref)), "DXIL reflection interface");
        return {std::move(data), std::move(container), std::move(ref)};
    }
};
// Keep DLLs loaded until process exit: reflection interfaces may outlive calls.
inline Runtime& runtime() {
    static Runtime instance(module_path(nullptr).parent_path());
    return instance;
}
inline Capabilities capabilities(ID3D12Device* device) {
    Capabilities c;
    // Query downward: older runtimes reject unknown enum values with E_INVALIDARG.
    for (uint32_t model = 0x69; model >= 0x60; --model) {
        D3D12_FEATURE_DATA_SHADER_MODEL data{static_cast<D3D_SHADER_MODEL>(model)};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &data, sizeof(data)))) {
            c.shaderModel = static_cast<uint32_t>(data.HighestShaderModel);
            break;
        }
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1)))) c.wave = !!o1.WaveOps;
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o4{};
    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &o4, sizeof(o4)))) c.native16 = !!o4.Native16BitShaderOpsSupported;
    return c;
}
}

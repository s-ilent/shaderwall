#pragma once
// The single HLSL compilation policy for the renderer, the release validation
// harness and the build tooling.
//
// ShaderWall targets D3D11 and Shader Model 5, so the compiler is the
// redistributable Direct3D HLSL compiler (d3dcompiler_47) rather than DXC.
// Previously three places compiled HLSL with three copies of the same flags and
// the build additionally shelled out to fxc.exe, which required an installed
// Windows SDK. They now share this file, and the same DLL is loaded explicitly
// so a pinned copy shipped beside the executable takes precedence over whatever
// the machine happens to have installed.
//
// DXC is deliberately absent: it belongs to a future D3D12 or Vulkan backend.
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <mutex>
#include <stdexcept>
#include <string>
namespace swcompile {
using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;

// Shared policy. A change here changes runtime, validation and packaged shaders
// together, which is the point: a build that compiles differently from the
// renderer is a source of defects that no test would attribute correctly.
inline constexpr UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
inline constexpr UINT stripFlags = D3DCOMPILER_STRIP_REFLECTION_DATA;
inline constexpr const char* entryPoint = "main";
inline constexpr const char* defaultProfile = "ps_5_0";
// The DLL name is also the packaged filename; keep the two in step.
inline constexpr const char* libraryName = "d3dcompiler_47.dll";

struct Api {
    decltype(&::D3DCompile) compile = nullptr;
    decltype(&::D3DReflect) reflect = nullptr;
    decltype(&::D3DStripShader) strip = nullptr;
    HMODULE module = nullptr;
    bool pinned = false;  // true when the copy beside the executable was loaded
};

inline std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::wstring executable_directory() {
    // GetModuleFileNameW truncates instead of reporting the needed size when the
    // buffer is too small, so grow until the result is shorter than the buffer.
    DWORD size = MAX_PATH;
    for (int attempt = 0; attempt < 4; ++attempt) {
        std::wstring buffer(size, L'\0');
        const DWORD written = GetModuleFileNameW(nullptr, buffer.data(), size);
        if (!written) return {};
        if (written < size) {
            buffer.resize(written);
            const auto slash = buffer.find_last_of(L"\\/");
            return slash == std::wstring::npos ? std::wstring{} : buffer.substr(0, slash);
        }
        size *= 2;
    }
    return {};
}

// Loads the compiler, preferring the pinned copy beside the executable. A missing
// pinned copy is not an error: an installed system copy is compatible because the
// ABI is frozen, and that keeps source builds working without a staged release.
inline Api load() {
    Api api;
    const auto directory = executable_directory();
    if (!directory.empty()) {
        const auto pinned = directory + L"\\" + std::wstring(libraryName, libraryName + std::char_traits<char>::length(libraryName));
        api.module = LoadLibraryExW(pinned.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        api.pinned = api.module != nullptr;
    }
    if (!api.module) api.module = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!api.module) throw std::runtime_error("Cannot load d3dcompiler_47.dll; reinstall ShaderWall or copy the DLL beside the executable");
    const auto resolve = [&api](const char* name) { return reinterpret_cast<void*>(GetProcAddress(api.module, name)); };
    api.compile = reinterpret_cast<decltype(api.compile)>(resolve("D3DCompile"));
    api.reflect = reinterpret_cast<decltype(api.reflect)>(resolve("D3DReflect"));
    api.strip = reinterpret_cast<decltype(api.strip)>(resolve("D3DStripShader"));
    if (!api.compile || !api.reflect) throw std::runtime_error("d3dcompiler_47.dll is missing a required entry point");
    return api;
}

// Loaded once per process. The module intentionally leaks: it is a DLL the
// process uses for its whole lifetime, and unloading during static teardown races
// with other threads still compiling.
inline const Api& api() {
    static const Api loaded = load();
    return loaded;
}

// The most recent include a compilation refused, empty when none was requested.
// A thread-local keeps concurrent compilations independent.
inline std::string& last_include_rejection() {
    static thread_local std::string name;
    return name;
}

// Refuses every include. Generated HLSL is self-contained, and the default
// handler resolves relative to the working directory, which made compilation
// depend on where the process happened to start.
struct IncludePolicy final : ID3DInclude {
    HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR fileName, LPCVOID, LPCVOID* data, UINT* bytes) override {
        (void)data;
        (void)bytes;
        last_include_rejection() = fileName ? fileName : "(unknown)";
        return E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE Close(LPCVOID) override { return S_OK; }
};

inline std::string diagnostics(ID3DBlob* errors) {
    if (!errors || !errors->GetBufferSize()) return {};
    std::string text(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
    // The blob is NUL terminated. Trim the terminator (and any padding) so a
    // caller appending its own note stays visible when this is printed as a C
    // string, which is how every diagnostic reaches the user.
    while (!text.empty() && text.back() == '\0') text.pop_back();
    return text;
}

// Non-throwing core shared by every caller. `name` only labels diagnostics.
inline HRESULT compile_raw(const void* data, size_t size, const char* profile, Blob& code, Blob& errors, const char* name = nullptr) {
    last_include_rejection().clear();
    IncludePolicy include;
    return api().compile(data, size, name, nullptr, &include, entryPoint, profile ? profile : defaultProfile, compileFlags, 0, &code, &errors);
}

// Throws with the compiler's own message, so a packaged build reports the same
// text an authoring build printed.
inline Blob compile(const std::string& source, const char* profile = defaultProfile, const char* name = nullptr) {
    Blob code, errors;
    const HRESULT hr = compile_raw(source.data(), source.size(), profile, code, errors, name);
    if (FAILED(hr) || !code) {
        const auto text = diagnostics(errors.Get());
        std::string message = "Shader compile failed for " + std::string(profile ? profile : defaultProfile);
        if (!text.empty()) message += ":\n" + text;
        const auto& refused = last_include_rejection();
        if (!refused.empty()) message += "\ninclude '" + refused + "' is not resolved: ShaderWall compiles a single self-contained source\n";
        throw std::runtime_error(message);
    }
    return code;
}

// Non-throwing by contract. `is_static()` and the exposure/reflection probes are
// noexcept and interpret a failed reflection as a negative answer, so a missing or
// truncated DLL must return a failure HRESULT instead of escaping as an exception
// across a noexcept boundary, which would terminate the process.
inline HRESULT reflect(const void* data, size_t size, REFIID iid, void** out) noexcept {
    try {
        return api().reflect(data, size, iid, out);
    } catch (...) {
        return E_FAIL;
    }
}

inline HRESULT strip(const void* data, size_t size, UINT flags, Blob& code) noexcept {
    try {
        if (!api().strip) return E_NOTIMPL;
        return api().strip(data, size, flags, &code);
    } catch (...) {
        return E_FAIL;
    }
}
}

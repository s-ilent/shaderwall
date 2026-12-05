#pragma once
#include "win_handle.h"
// Included by main.cpp after Windows and standard library declarations.
#include <cwctype>
#include <utility>
#include <d3d11shader.h>
#include "file_io.h"
#include "package.h"
namespace shader_source {
using Path = std::filesystem::path;
enum class Kind { Hlsl,
    Glsl,
    Json,
    Dxbc,
    Package };
inline Kind kind(const Path& path) {
    auto ext = path.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    if (ext == L".hlsl") return Kind::Hlsl;
    if (ext == L".glsl") return Kind::Glsl;
    if (ext == L".json") return Kind::Json;
    if (ext == L".dxbc") return Kind::Dxbc;
    if (ext == L".swp") return Kind::Package;
    throw std::runtime_error("Shader extension must be .hlsl, .glsl, .json, .dxbc or .swp");
}
inline const wchar_t* extension(Kind k) {
    switch (k) {
    case Kind::Hlsl: return L".hlsl";
    case Kind::Glsl: return L".glsl";
    case Kind::Json: return L".json";
    case Kind::Dxbc: return L".dxbc";
    case Kind::Package: return L".swp";
    }
    return L"";
}
inline constexpr size_t maxSource = 8u * 1024u * 1024u;
inline std::string read(const Path& p, size_t limit) { return swfile::read(p, limit, "shader file"); }
inline std::string read(const Path& p) {
    auto ext = p.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return read(p, ext == L".swp" ? swp::MaxPackage : maxSource);
}
inline void write(const Path& p, const std::string& bytes) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("Cannot write shader file");
}
inline std::wstring env(const wchar_t* key) {
    DWORD n = GetEnvironmentVariableW(key, nullptr, 0);
    if (!n) return {};
    std::wstring s(n, L'\0');
    DWORD used = GetEnvironmentVariableW(key, s.data(), n);
    if (!used || used >= n) return {};
    s.resize(used);
    return s;
}
inline Path executable_dir() {
    std::wstring p(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, p.data(), static_cast<DWORD>(p.size()));
    if (!n || n >= p.size()) throw std::runtime_error("Cannot locate ShaderWall executable");
    p.resize(n);
    return Path(p).parent_path();
}
inline Path python_exe() {
    auto configured = env(L"SHADERWALL_PYTHON");
    if (!configured.empty()) {
        Path p(configured);
        if (!p.is_absolute() || !std::filesystem::is_regular_file(p)) throw std::runtime_error("SHADERWALL_PYTHON must be the absolute path to python.exe");
        return p;
    }
    auto path = env(L"PATH");
    std::wstring result(32768, L'\0');
    DWORD n = path.empty() ? 0 : SearchPathW(path.c_str(), L"python.exe", nullptr, static_cast<DWORD>(result.size()), result.data(), nullptr);
    if (!n || n >= result.size()) throw std::runtime_error("Python 3.9+ not found; set SHADERWALL_PYTHON or use precompiled .dxbc");
    result.resize(n);
    return Path(result);
}
// Windows CRT argument quoting (including trailing backslashes and embedded quotes).
inline std::wstring quote(const std::wstring& s) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'\"') {
            out.append(slashes * 2 + 1, L'\\');
            out += c;
        } else {
            out.append(slashes, L'\\');
            out += c;
        }
        slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    return out + L'\"';
}
using Handle = swwin::Handle;
// Shared lifecycle for the renderer translator and editor importer. Only the
// caller chooses the Python arguments and redirection; neither uses a shell.
inline void check_cancel(HANDLE stop) {
    if (stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) throw std::runtime_error("Shader compilation cancelled");
}
inline DWORD run_compiler_job(const Path& exe, std::wstring command, const Path& dir, STARTUPINFOW& si, bool inherit, DWORD flags, HANDLE stop) {
    check_cancel(stop);
    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (!job.h) throw std::runtime_error("Cannot create compiler job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &lim, sizeof lim)) throw std::runtime_error("Cannot configure compiler job");
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, inherit ? TRUE : FALSE, flags | CREATE_SUSPENDED, nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi)) throw std::runtime_error("Cannot launch shader compiler Python; check SHADERWALL_PYTHON");
    Handle process(pi.hProcess), thread(pi.hThread);
    if (!AssignProcessToJobObject(job.h, process.h) || ResumeThread(thread.h) == DWORD(-1)) {
        TerminateProcess(process.h, 1);
        WaitForSingleObject(process.h, 5000);
        throw std::runtime_error("Cannot start compiler within its cancellation job");
    }
    HANDLE waits[]{stop, process.h};
    const DWORD wait = stop ? WaitForMultipleObjects(2, waits, FALSE, 180000) : WaitForSingleObject(process.h, 180000);
    if (wait != (stop ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0)) {
        TerminateJobObject(job.h, 1);
        WaitForSingleObject(process.h, 5000);
        throw std::runtime_error(stop && wait == WAIT_OBJECT_0 ? "Shader compilation cancelled" : "Shader compiler timed out or wait failed");
    }
    DWORD code = 1;
    if (!GetExitCodeProcess(process.h, &code)) throw std::runtime_error("Cannot read shader compiler exit status");
    return code;
}
struct TempFile {
    Path path;
    TempFile() {
        wchar_t dir[MAX_PATH + 1]{}, name[MAX_PATH + 1]{};
        DWORD n = GetTempPathW(MAX_PATH, dir);
        if (!n || n >= MAX_PATH || !GetTempFileNameW(dir, L"swa", 0, name)) throw std::runtime_error("Cannot create shader compiler temporary file");
        path = name;
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;
    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};
inline std::string translate(const std::string& source, Kind k, HANDLE stop, bool quiet = false) {
    if (k != Kind::Glsl && k != Kind::Json) throw std::runtime_error("Not a GLSL input");
    auto python = python_exe();
    auto script = executable_dir() / L"tools" / L"compile_shader.py";
    if (!std::filesystem::is_regular_file(script)) throw std::runtime_error("Missing tools/compile_shader.py next to ShaderWall.exe");
    TempFile input, output;
    write(input.path, source);
    std::wstring command = quote(python.wstring()) + L" -I " + quote(script.wstring()) + L" " + quote(input.path.wstring()) + L" --format " + (k == Kind::Glsl ? L"glsl" : L"json") + L" --output " + quote(output.path.wstring());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    if (run_compiler_job(python, std::move(command), {}, si, false, quiet ? CREATE_NO_WINDOW : 0, stop) != 0) throw std::runtime_error("GLSL compiler failed; see preceding diagnostics");
    auto bytes = read(output.path, maxSource);
    if (bytes.size() < 32 || bytes.compare(0, 4, "DXBC") != 0) throw std::runtime_error("Compiler did not return DXBC");
    return bytes;
}
struct Loaded {
    Kind type;
    std::string source, bytecode;
    // A raw DXBC file is already the compiled bytecode. Keep only one copy,
    // while retaining the original source for benchmark snapshots.
    const std::string& compiled_bytes() const { return type == Kind::Dxbc ? source : bytecode; }
};
inline Loaded prepare(const Path& path, HANDLE stop, bool quiet = false) {
    const auto k = kind(path);
    Loaded s{k, read(path, k == Kind::Package ? swp::MaxPackage : maxSource), {}};
    if (k == Kind::Glsl || k == Kind::Json)
        s.bytecode = translate(s.source, k, stop, quiet);
    return s;
}
// Reject unsupported binding types or constant-buffer sizes before creating the shader.
// The producer must still obey the documented byte layout; reflection cannot prove semantic meaning.
struct Bindings {
    bool date = false, display = false, lut = false;
    unsigned lutSlot = 0;
};
inline Bindings inspect_bindings(const std::string& bytes) {
    if (bytes.size() < 32 || bytes.compare(0, 4, "DXBC") != 0) throw std::runtime_error("Expected ShaderWall SM5 DXBC bytecode");
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    if (FAILED(D3DReflect(bytes.data(), bytes.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) throw std::runtime_error("Cannot reflect DXBC; use ShaderWall compiler output with reflection retained");
    D3D11_SHADER_DESC desc{};
    if (FAILED(reflection->GetDesc(&desc))) throw std::runtime_error("Cannot inspect shader resources");
    Bindings result;
    unsigned lutTexture = 0, lutSampler = 0;
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(reflection->GetResourceBindingDesc(i, &bind)) || bind.BindCount != 1) throw std::runtime_error("Unsupported shader resource binding");
        if ((bind.BindPoint == 8 || bind.BindPoint == 9) && bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D && !lutTexture) {
            lutTexture = bind.BindPoint;
            continue;
        }
        if ((bind.BindPoint == 8 || bind.BindPoint == 9) && bind.Type == D3D_SIT_SAMPLER && !lutSampler) {
            lutSampler = bind.BindPoint;
            continue;
        }
        if (bind.Type != D3D_SIT_CBUFFER || (bind.BindPoint > 1 && bind.BindPoint != 7)) throw std::runtime_error("Unsupported shader resource binding (single-pass DXBC supports b0/b1/b7 and host LUT t8/s8 or t9/s9)");
        auto* cb = reflection->GetConstantBufferByName(bind.Name);
        D3D11_SHADER_BUFFER_DESC buffer{};
        if (!cb || FAILED(cb->GetDesc(&buffer)) || buffer.Size > (bind.BindPoint == 1 ? 16u : 32u)) throw std::runtime_error("DXBC constant-buffer ABI mismatch");
        result.date |= bind.BindPoint == 1;
        result.display |= bind.BindPoint == 7;
    }
    if (lutTexture != lutSampler || (lutTexture && !result.display)) throw std::runtime_error("Incomplete colour LUT binding");
    result.lut = lutTexture != 0;
    result.lutSlot = lutTexture;
    return result;
}
inline bool uses_date(const std::string& bytes) { return inspect_bindings(bytes).date; }
}

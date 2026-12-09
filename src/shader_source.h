#pragma once
#include "win_handle.h"
// Included by main.cpp after Windows and standard library declarations.
#include <cwctype>
#include <utility>
#include <string_view>
#include <d3d11shader.h>
#include "file_io.h"
#include "utf8_path.h"
#include "package.h"
#include "shader_compiler.h"
#include "shader_formats.h"
#include "shader_parameters.h"
#include "shader_toolchain.h"
#include "static_policy.h"
#include "exposure_reflection.h"
// Graph source is compiled by this same header: the resident engine must not
// depend on Python or an external compiler for a bundled wallpaper.
#include "graph_compile.h"
namespace shader_source {
using Path = std::filesystem::path;
enum class Kind { Hlsl,
    Glsl,
    Json,
    Dxbc,
#ifdef SW_DXC_EXPERIMENT
    Dxil,
#endif
    Package,
    Graph };
// Membership and the accepted extensions come from shader_formats.h; this maps a
// registered format onto the loader's own dispatch.
inline Kind kind(const Path& path) {
    auto ext = path.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    const std::string narrow(ext.begin(), ext.end());
    const auto* format = swformat::find(narrow);
    if (!format) throw std::runtime_error("Unsupported shader extension: " + narrow);
    switch (format->kind) {
    case swformat::Kind::Hlsl: return Kind::Hlsl;
    case swformat::Kind::Glsl: return Kind::Glsl;
    case swformat::Kind::Json: return Kind::Json;
    case swformat::Kind::Dxbc: return Kind::Dxbc;
    case swformat::Kind::Package: return Kind::Package;
    case swformat::Kind::Graph: return Kind::Graph;
    }
    throw std::runtime_error("Unsupported shader extension: " + narrow);
}
inline const wchar_t* extension(Kind k) {
    switch (k) {
    case Kind::Hlsl: return L".hlsl";
    case Kind::Glsl: return L".glsl";
    case Kind::Json: return L".json";
    case Kind::Dxbc: return L".dxbc";
#ifdef SW_DXC_EXPERIMENT
    case Kind::Dxil: return L".dxil";
#endif
    case Kind::Package: return L".swp";
    case Kind::Graph: return L".swg";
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
// Compiled graph bytecode cache. Kept in the per-user local app data directory
// so a bundled wallpaper reuses its compilation across runs, and so a read-only
// install directory still works.
inline Path graph_cache_dir() {
    auto configured = env(L"SHADERWALL_GRAPH_CACHE");
    if (!configured.empty()) return Path(configured);
    auto local = env(L"LOCALAPPDATA");
    if (local.empty()) return {};
    return Path(local) / L"ShaderWall" / L"graph-cache-v1";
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
// Translate a GLSL/JSON wallpaper for the renderer that will draw it. Direct3D
// 12 submits DXIL only, so the translator is asked for HLSL and DXC compiles
// that; Direct3D 11 keeps the translator's own DXBC output.
inline std::string translate(const std::string& source, Kind k, HANDLE stop, swshader::Toolchain toolchain, bool quiet = false) {
    if (k != Kind::Glsl && k != Kind::Json) throw std::runtime_error("Not a GLSL input");
    auto python = python_exe();
    auto script = executable_dir() / L"tools" / L"compile_shader.py";
    if (!std::filesystem::is_regular_file(script)) throw std::runtime_error("Missing tools/compile_shader.py next to ShaderWall.exe");
    TempFile input, output;
    write(input.path, source);
    const bool dxc = toolchain == swshader::Toolchain::Dxc;
    std::wstring command = quote(python.wstring()) + L" -I " + quote(script.wstring()) + L" " + quote(input.path.wstring()) + L" --format " + (k == Kind::Glsl ? L"glsl" : L"json") + L" --output " + quote(output.path.wstring());
    if (dxc) command += L" --translate-only";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    if (run_compiler_job(python, std::move(command), {}, si, false, quiet ? CREATE_NO_WINDOW : 0, stop) != 0) throw std::runtime_error("GLSL compiler failed; see preceding diagnostics");
    auto bytes = read(output.path, maxSource);
    if (dxc) {
#ifdef SW_DXC_EXPERIMENT
        // The translator emits a complete HLSL shader, so it is compiled as-is
        // rather than wrapped a second time.
        try {
            return swdxc::runtime().compile(bytes, "ps_6_0");
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string("DXC rejected the translated HLSL: ") + e.what());
        }
#else
        throw std::runtime_error("DXC toolchain requested but this build has no DXC runtime");
#endif
    }
    if (swshader::container(bytes) != swshader::Container::Dxbc) throw std::runtime_error("Compiler did not return DXBC");
    return bytes;
}
struct Loaded {
    Kind type;
    std::string source, bytecode;
    // A native graph source compiles into a package here, once, at load time.
    // The renderer owns the device, so it asks for this rather than compiling.
    swp::Package graphPackage;
    bool hasGraph = false;
    // Raw bytecode needs only one copy, retained for benchmark snapshots.
    const std::string& compiled_bytes() const {
#ifdef SW_DXC_EXPERIMENT
        if (type == Kind::Dxil) return source;
#endif
        return type == Kind::Dxbc ? source : bytecode;
    }
};
inline Loaded prepare(const Path& path, HANDLE stop, swshader::Toolchain toolchain, bool quiet = false) {
    const auto k = kind(path);
    Loaded s{k, read(path, k == Kind::Package ? swp::MaxPackage : maxSource), {}};
    if (k == Kind::Glsl || k == Kind::Json)
        s.bytecode = translate(s.source, k, stop, toolchain, quiet);
    else if (k == Kind::Graph) {
        check_cancel(stop);
        const auto graph = swg::parse_source(s.source);
        // The cache lives beside the compiler's own state, keyed by the wrapped
        // pass source and the toolchain, so a bundled graph compiles once per
        // renderer and is reused.
        const auto stem = swutf8::path(path.stem());
        s.graphPackage = swgc::compile_cached(graph, std::string(stem.begin(), stem.end()), graph_cache_dir(), toolchain, true);
        s.hasGraph = true;
        check_cancel(stop);
    }
    return s;
}
// Presentation-only metadata queries must not compile a graph, so they read the
// schema straight from the source text.
inline swparam::Schema graph_schema(const std::string& text) { return swg::parse_source(text).schema; }
// Reject unsupported binding types or constant-buffer sizes before creating the shader.
// The producer must still obey the documented byte layout; reflection cannot prove semantic meaning.
struct Bindings {
    bool date = false, display = false, lut = false;
    unsigned lutSlot = 0;
    bool parameters = false, cursor = false, exposure = false;
    bool animation = false; // Reflected b5, the host animation timing block.
    bool frame = false;     // Reflected b0, not a guess from source text.
};
// Metadata-dependent registers are accepted only for native source with its schema.
inline void inspect_input_buffer(ID3D11ShaderReflectionConstantBuffer* cb, const D3D11_SHADER_BUFFER_DESC& buffer, unsigned slot, const swparam::Schema& schema) {
    const bool parameters = slot == swparam::parameterSlot;
    const size_t limit = parameters ? schema.parameters.size() * sizeof(swparam::Slot) : sizeof(swparam::Cursor);
    if (!limit || (!parameters && !schema.cursor) || buffer.Type != D3D_CT_CBUFFER || !buffer.Name || std::string_view(buffer.Name) != (parameters ? "SWParameters" : "SWCursor") || !buffer.Variables || buffer.Size > limit || buffer.Size % 16 != 0) throw std::runtime_error("Shader input buffer ABI mismatch");
    bool used = false;
    for (UINT i = 0; i < buffer.Variables; ++i) {
        auto* var = cb->GetVariableByIndex(i);
        D3D11_SHADER_VARIABLE_DESC v{};
        D3D11_SHADER_TYPE_DESC t{};
        if (!var || FAILED(var->GetDesc(&v)) || !v.Name || !var->GetType() || FAILED(var->GetType()->GetDesc(&t))) throw std::runtime_error("Shader input reflection failed");
        UINT offset = 0, columns = 1;
        D3D_SHADER_VARIABLE_TYPE type = D3D_SVT_UINT;
        if (parameters) {
            size_t index = 0;
            while (index < schema.parameters.size() && "swParam_" + schema.parameters[index].key != v.Name) ++index;
            if (index == schema.parameters.size()) throw std::runtime_error("Unknown reflected shader parameter");
            const auto kind = schema.parameters[index].kind;
            offset = static_cast<UINT>(index * sizeof(swparam::Slot));
            type = kind == swparam::Kind::Float || kind == swparam::Kind::Color ? D3D_SVT_FLOAT : kind == swparam::Kind::Bool ? D3D_SVT_UINT
                                                                                                                              : D3D_SVT_INT;
            columns = kind == swparam::Kind::Color ? 3u : 1u;
        } else if (std::string_view(v.Name) == "iCursor") {
            type = D3D_SVT_FLOAT;
            columns = 2;
        } else if (std::string_view(v.Name) == "iCursorValid")
            offset = 8;
        else if (std::string_view(v.Name) == "iCursorButtons")
            offset = 12;
        else
            throw std::runtime_error("Unknown reflected cursor field");
        if (v.StartOffset != offset || v.Size != columns * 4 || v.StartOffset > buffer.Size || v.Size > buffer.Size - v.StartOffset || t.Type != type || t.Class != (columns == 1 ? D3D_SVC_SCALAR : D3D_SVC_VECTOR) || t.Rows != 1 || t.Columns != columns || t.Elements || t.Members) throw std::runtime_error("Shader input field ABI mismatch");
        used |= (v.uFlags & D3D_SVF_USED) != 0;
    }
    if (!used) throw std::runtime_error("Ambiguous shader input reflection");
}
inline Bindings inspect_bindings(const std::string& bytes, const swparam::Schema* schema = nullptr) {
    if (bytes.size() < 32 || bytes.compare(0, 4, "DXBC") != 0) throw std::runtime_error("Expected ShaderWall SM5 DXBC bytecode");
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    if (FAILED(swcompile::reflect(bytes.data(), bytes.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) throw std::runtime_error("Cannot reflect DXBC; use ShaderWall compiler output with reflection retained");
    D3D11_SHADER_DESC desc{};
    if (FAILED(reflection->GetDesc(&desc))) throw std::runtime_error("Cannot inspect shader resources");
    Bindings result;
    unsigned lutTexture = 0, lutSampler = 0;
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(reflection->GetResourceBindingDesc(i, &bind)) || bind.BindCount != 1) throw std::runtime_error("Unsupported shader resource binding");
        if (swstatic::host_lut_slot(bind.BindPoint) && bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D && !lutTexture) {
            lutTexture = bind.BindPoint;
            continue;
        }
        if (swstatic::host_lut_slot(bind.BindPoint) && bind.Type == D3D_SIT_SAMPLER && !lutSampler) {
            lutSampler = bind.BindPoint;
            continue;
        }
        if (bind.Type != D3D_SIT_CBUFFER || !bind.Name) throw std::runtime_error("Unsupported shader resource binding");
        auto* cb = reflection->GetConstantBufferByName(bind.Name);
        D3D11_SHADER_BUFFER_DESC buffer{};
        if (!cb || FAILED(cb->GetDesc(&buffer))) throw std::runtime_error("DXBC constant-buffer reflection failed");
        if (bind.BindPoint == swparam::parameterSlot || bind.BindPoint == swparam::cursorSlot) {
            if (!schema) throw std::runtime_error("Shader input metadata required; raw DXBC does not support b3/b4");
            inspect_input_buffer(cb, buffer, bind.BindPoint, *schema);
            result.parameters |= bind.BindPoint == swparam::parameterSlot;
            result.cursor |= bind.BindPoint == swparam::cursorSlot;
        } else if (bind.BindPoint == 5) {
            // The host animation block: two floats and padding. It is written by
            // the renderer, never by the artwork, so it carries no ABI the
            // caller must validate beyond its size.
            if (!cb || buffer.Type != D3D_CT_CBUFFER || buffer.Size > 16u || buffer.Size % 16 != 0) throw std::runtime_error("DXBC animation block ABI mismatch");
            result.animation = true;
        } else {
            if ((bind.BindPoint > 1 && bind.BindPoint != 7) || buffer.Size > (bind.BindPoint == 1 ? 16u : 32u)) throw std::runtime_error("DXBC constant-buffer ABI mismatch");
            result.frame |= bind.BindPoint == 0;
            result.date |= bind.BindPoint == 1;
            result.display |= bind.BindPoint == 7;
            if (bind.BindPoint == 7) result.exposure = swexposure::reflected(cb, buffer);
        }
    }
    if (lutTexture != lutSampler || (lutTexture && !result.display)) throw std::runtime_error("Incomplete colour LUT binding");
    result.lut = lutTexture != 0;
    result.lutSlot = lutTexture;
    return result;
}
inline bool exposure_supported(const Path& path) {
    const auto k = kind(path);
    // Native HLSL, translated graph inputs and native graph source all compile
    // against the current wrapper, so they can carry the exposure binding.
    if (k == Kind::Hlsl || k == Kind::Glsl || k == Kind::Json || k == Kind::Graph) return true;
    if (k == Kind::Dxbc) return inspect_bindings(read(path)).exposure;
#ifdef SW_DXC_EXPERIMENT
    // The editor still uses DXBC. Actual DXIL exposure support is checked by
    // the renderer's DXIL reflection when it loads the shader.
    if (k == Kind::Dxil) return false;
#endif
    const auto package = swp::parse(read(path));
    for (const auto& p : package.passes)
        if (p.id == 4) return swexposure::reflected_bytecode(p.code);
    return false;
}
inline bool uses_date(const std::string& bytes) { return inspect_bindings(bytes).date; }
}

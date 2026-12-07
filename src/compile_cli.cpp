// Minimal build-tooling frontend for the shared HLSL compiler.
//
// ShaderWall previously required fxc.exe to turn generated HLSL into DXBC, which
// meant an installed Windows SDK on every authoring machine. This executable uses
// the same `swcompile` policy the renderer uses, so a packaged build, a validation
// run and an authoring build compile with one compiler and one set of flags.
#include <windows.h>
#include "version.h"
#include "shader_compiler.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {
inline constexpr size_t maxSource = 32u * 1024u * 1024u, maxOutput = 8u * 1024u * 1024u;

void usage() {
    std::fprintf(stderr,
        "Usage: ShaderWallCompile --input FILE --output FILE [options]\n"
        "  --profile NAME       Shader model profile, default %s\n"
        "  --name LABEL         Source name used in diagnostics\n"
        "  --strip-reflection   Remove reflection data from the output\n"
        "  --check              Compile without writing the output\n"
        "  --compiler           Print the loaded compiler and exit\n"
        "  --version            Print the version and exit\n",
        swcompile::defaultProfile);
}

bool read_file(const wchar_t* path, std::vector<char>& bytes, std::string& error) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "Cannot open input file";
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > maxSource) {
        CloseHandle(file);
        error = "Input file is missing, unreadable or oversized";
        return false;
    }
    bytes.resize(static_cast<size_t>(size.QuadPart));
    DWORD total = 0;
    while (total < static_cast<DWORD>(size.QuadPart)) {
        DWORD read = 0;
        const DWORD wanted = static_cast<DWORD>(size.QuadPart) - total;
        if (!ReadFile(file, bytes.data() + total, wanted, &read, nullptr) || !read) {
            CloseHandle(file);
            error = "Cannot read input file";
            return false;
        }
        total += read;
    }
    CloseHandle(file);
    return true;
}

// Write beside the destination and rename, so a failed write can never leave a
// half-written DXBC that a later run would treat as a valid cache entry.
bool write_file_atomic(const wchar_t* path, const void* data, size_t size, std::string& error) {
    const std::wstring temporary = std::wstring(path) + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "Cannot create output file";
        return false;
    }
    const auto* bytes = static_cast<const char*>(data);
    DWORD total = 0;
    while (total < size) {
        DWORD written = 0;
        const DWORD wanted = static_cast<DWORD>(size - total);
        if (!WriteFile(file, bytes + total, wanted, &written, nullptr) || !written) {
            CloseHandle(file);
            DeleteFileW(temporary.c_str());
            error = "Cannot write output file";
            return false;
        }
        total += written;
    }
    CloseHandle(file);
    if (!MoveFileExW(temporary.c_str(), path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temporary.c_str());
        error = "Cannot replace output file";
        return false;
    }
    return true;
}

std::wstring compiler_path() {
    // The loader prefers the pinned copy beside the executable; report the module
    // that actually resolved so a build log can prove which one ran.
    wchar_t buffer[MAX_PATH * 2]{};
    const DWORD written = GetModuleFileNameW(swcompile::api().module, buffer, static_cast<DWORD>(sizeof buffer / sizeof buffer[0]));
    if (!written || written >= sizeof buffer / sizeof buffer[0]) return L"unknown";
    return std::wstring(buffer, written);
}
}

int wmain(int argc, wchar_t** argv) {
    std::wstring input, output, profile, name;
    bool strip = false, check = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        const bool takesValue = arg == L"--input" || arg == L"--output" || arg == L"--profile" || arg == L"--name";
        if (takesValue && i + 1 >= argc) {
            std::fprintf(stderr, "ShaderWallCompile: %s requires a value\n", swcompile::narrow(arg).c_str());
            return 2;
        }
        if (arg == L"--input")
            input = argv[++i];
        else if (arg == L"--output")
            output = argv[++i];
        else if (arg == L"--profile")
            profile = argv[++i];
        else if (arg == L"--name")
            name = argv[++i];
        else if (arg == L"--strip-reflection")
            strip = true;
        else if (arg == L"--check")
            check = true;
        else if (arg == L"--version") {
            std::printf("ShaderWallCompile %s\n", SW_VERSION_LABEL);
            return 0;
        } else if (arg == L"--compiler") {
            try {
                const auto& api = swcompile::api();
                std::printf("%s %s\n", api.pinned ? "pinned" : "system", swcompile::narrow(compiler_path()).c_str());
                return 0;
            } catch (const std::exception& e) {
                std::fprintf(stderr, "ShaderWallCompile: %s\n", e.what());
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (input.empty() || (output.empty() && !check)) {
        usage();
        return 2;
    }
    try {
        std::vector<char> source;
        std::string error;
        if (!read_file(input.c_str(), source, error)) {
            std::fprintf(stderr, "ShaderWallCompile: %s\n", error.c_str());
            return 1;
        }
        if (source.empty()) {
            std::fprintf(stderr, "ShaderWallCompile: input file is empty\n");
            return 1;
        }
        // A UTF-8 BOM is legal in a file but D3DCompile reports it as an unknown
        // token; strip it so an authoring tool may save either form.
        if (source.size() >= 3 && static_cast<unsigned char>(source[0]) == 0xEF && static_cast<unsigned char>(source[1]) == 0xBB && static_cast<unsigned char>(source[2]) == 0xBF)
            source.erase(source.begin(), source.begin() + 3);
        const auto profileText = swcompile::narrow(profile);
        const auto nameText = swcompile::narrow(name);
        swcompile::Blob code, errors;
        const HRESULT hr = swcompile::compile_raw(source.data(), source.size(), profileText.empty() ? nullptr : profileText.c_str(), code, errors,
            nameText.empty() ? nullptr : nameText.c_str());
        const auto text = swcompile::diagnostics(errors.Get());
        if (!text.empty()) std::fprintf(stderr, "%s\n", text.c_str());
        if (FAILED(hr) || !code) {
            std::fprintf(stderr, "ShaderWallCompile: compile failed (HRESULT %08lX)\n", static_cast<unsigned long>(hr));
            return 1;
        }
        const void* bytes = code->GetBufferPointer();
        size_t size = code->GetBufferSize();
        swcompile::Blob stripped;
        if (strip && SUCCEEDED(swcompile::strip(bytes, size, swcompile::stripFlags, stripped)) && stripped) {
            bytes = stripped->GetBufferPointer();
            size = stripped->GetBufferSize();
        }
        if (size > maxOutput) {
            std::fprintf(stderr, "ShaderWallCompile: output exceeds size limit\n");
            return 1;
        }
        if (!check && !write_file_atomic(output.c_str(), bytes, size, error)) {
            std::fprintf(stderr, "ShaderWallCompile: %s\n", error.c_str());
            return 1;
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ShaderWallCompile: %s\n", e.what());
        return 1;
    }
}

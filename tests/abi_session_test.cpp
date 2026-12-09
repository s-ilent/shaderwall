// Experimental multi-TU driver. Calls the original exact ABI test bodies,
// not a second implementation. Standalone test targets remain unchanged.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <chrono>
#include <iostream>
#include <vector>
#include <string>
#include <string_view>
#include "verify_d3d11_session.h"
using swverify::D3D11Session;
namespace fs = std::filesystem;
int swverify_shader_abi_test(int, wchar_t**, D3D11Session&);
int swverify_graph_abi_test(int, wchar_t**, D3D11Session&);
int swverify_graph_inputs_abi_test(int, wchar_t**, D3D11Session&);
int swverify_culture_abi_test(int, wchar_t**, D3D11Session&);
int swverify_hdr_abi_test(int, wchar_t**, D3D11Session&);

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 3) throw std::runtime_error("usage: abi_session_test <validation-dir> <shader-dir>");
        const fs::path val = fs::absolute(argv[1]), shaders = fs::absolute(argv[2]);
        using Fn = int(*)(int, wchar_t**, D3D11Session&);
        struct Case { const char* name; Fn fn; std::vector<fs::path> inputs; };
        const Case cases[] = {
            {"shader_abi_test", swverify_shader_abi_test, {val/"abi-test.dxbc"}},
            {"graph_abi_test", swverify_graph_abi_test, {val/"fixture.swp"}},
            {"graph_inputs_abi_test", swverify_graph_inputs_abi_test, {val/"graph-inputs.swp"}},
            {"culture_abi_test", swverify_culture_abi_test, {val/"culture.swp"}},
            {"hdr_abi_test", swverify_hdr_abi_test, {shaders/"hdr-abi.hlsl",val/"hdr-abi.dxbc",val/"hdr-graph.swp"}},
        };
        // Fail before touching the GPU if any fixture is missing.
        for (const auto& test : cases)
            for (const auto& input : test.inputs)
                if (!fs::is_regular_file(input)) throw std::runtime_error("Missing ABI fixture; run original GLSL/graph/HDR validators first");
        const auto all = std::chrono::steady_clock::now();
        D3D11Session session;
        for (const auto& test : cases) {
            const std::string_view name(test.name);
            std::vector<std::wstring> storage{std::wstring(name.begin(), name.end())};
            for (const auto& input : test.inputs) storage.push_back(input.wstring());
            std::vector<wchar_t*> args;
            for (auto& arg : storage) args.push_back(arg.data());
            args.push_back(nullptr);
            const auto start = std::chrono::steady_clock::now();
            session.begin_case();
            if (test.fn(static_cast<int>(storage.size()), args.data(), session) != 0) {
                std::cerr << "ABI CASE FAIL " << test.name << '\n';
                return 1;
            }
            session.end_case();
            std::cout << "ABI CASE PASS " << test.name << " ms="
                       << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count() << '\n';
        }
        if (session.devices() != 1 || session.cases() != 5) throw std::runtime_error("Incomplete shared ABI session");
        std::cout << "ABI SESSION devices=" << std::dec << session.devices() << " cases=" << session.cases()
                  << " ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-all).count() << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ABI SESSION FAIL " << e.what() << '\n';
        return 1;
    }
}

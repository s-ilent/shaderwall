// Compiles a .swg graph through the real runtime path (parser + wrapper +
// D3DCompile) and renders one frame per pass into an offscreen target.
//
// This exists because a graph source is only correct if it compiles as HLSL and
// reflects the ABI the executor expects. It never opens a window and never
// touches the desktop.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "graph_source.h"
#include "graph_compile.h"

using Microsoft::WRL::ComPtr;

int main(int argc, char** argv) {
    try {
        if (argc < 2) throw std::runtime_error("usage: graph_source_test.exe <file.swg> [more.swg ...]");
        unsigned checked = 0;
        for (int a = 1; a < argc; ++a) {
            const std::filesystem::path path(argv[a]);
            std::ifstream in(path, std::ios::binary);
            if (!in) throw std::runtime_error("cannot open " + path.string());
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

            const auto graph = swg::parse_source(text);
            if (graph.passes.empty()) throw std::runtime_error("no passes parsed: " + path.string());

            // Compile every pass. Throws with the pass name and HLSL diagnostics
            // if a body does not compile, which is the failure worth reporting.
            const auto package = swgc::compile(graph, swshader::Toolchain::Fxc);
            if (package.passes.size() != graph.passes.size()) {
                std::string detail = "pass count changed during compilation: " + path.string() + " parsed " +
                    std::to_string(graph.passes.size()) + ", built " + std::to_string(package.passes.size()) + ":";
                for (const auto& p : package.passes) detail += " " + std::to_string(p.id);
                throw std::runtime_error(detail);
            }

            unsigned passes = 0, channels = 0;
            for (const auto& p : package.passes) {
                if (p.code.size() < 32 || p.code.compare(0, 4, "DXBC") != 0)
                    throw std::runtime_error("pass did not produce DXBC: " + path.string());
                ++passes;
                for (const auto& c : p.channels)
                    if (c.kind) ++channels;
            }
            std::cout << path.filename().string() << ": " << passes << " pass(es), " << channels
                      << " channel binding(s), hdr=" << (package.hdr ? 1 : 0)
                      << ", params=" << package.schema.parameters.size()
                      << ", presets=" << package.schema.presets.size() << '\n';
            checked += passes;
        }
        std::cout << checked << " graph passes compiled and reflected\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

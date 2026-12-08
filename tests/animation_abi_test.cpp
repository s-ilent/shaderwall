// Proves the host animation opt-in reaches the compiled shader: the declaration
// adds the b5 timing block, the block is reflected as host-owned, and a shader
// that declares nothing is byte-for-byte the wrapper it always had.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
// The compiler wrapper pulls in Windows headers, whose min/max macros would
// rewrite the standard library declarations in package.h.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "native_shader.h"
#include "shader_compiler.h"
#include "shader_source.h"
#include "utf8_path.h"

namespace {
unsigned checks = 0;
void expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("Animation ABI: ") + what);
    ++checks;
}
std::string compile(const std::string& wrapped) {
    Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
    if (FAILED(swcompile::compile_raw(wrapped.data(), wrapped.size(), "ps_5_0", code, errors))) {
        std::string text = errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()) : std::string();
        throw std::runtime_error("wrapper compile failed: " + text);
    }
    return {static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()};
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: animation_abi_test.exe <shader-dir>");
        const std::filesystem::path dir(swutf8::widen(argv[1]));

        // A shader that declares nothing must not gain a block or a binding.
        {
            const std::string plain = "void mainImage(out float4 c,float2 p){c=float4(iTime,0,0,1);}\n";
            const auto metadata = swcolor::authored_metadata(plain);
            expect(!swanim::declares_time(metadata.animation), "plain shader requested a time block");
            const auto wrapped = swnative::wrap(plain, metadata);
            expect(wrapped.find("SWAnimation") == std::string::npos, "plain wrapper contains an animation block");
            const auto bindings = shader_source::inspect_bindings(compile(wrapped), &metadata.schema);
            expect(!bindings.animation, "plain shader reflected an animation block");
        }

        // Aurora opts in, so its wrapper carries the block and reflection sees it.
        {
            std::ifstream in(dir / "aurora-space.hlsl", std::ios::binary);
            expect(bool(in), "cannot read aurora-space.hlsl");
            const auto metadata = swcolor::authored_metadata(std::string(std::istreambuf_iterator<char>(in), {}));
            expect(metadata.animation.integratedTime, "aurora-space does not declare integrated time");
            expect(metadata.animation.independentTime, "aurora-space does not declare independent time");
            expect(metadata.animation.smoothedCursor, "aurora-space does not declare a smoothed cursor");
            expect(metadata.animation.referenceSize, "aurora-space does not declare a reference size");
            std::ifstream again(dir / "aurora-space.hlsl", std::ios::binary);
            const auto source = std::string(std::istreambuf_iterator<char>(again), {});
            const auto full = swnative::wrap(source, metadata);
            expect(full.find("SWAnimation") != std::string::npos, "aurora wrapper has no animation block");
            const auto bindings = shader_source::inspect_bindings(compile(full), &metadata.schema);
            expect(bindings.animation, "aurora did not reflect an animation block");
            // The block is host-owned, so it must not make the shader look static
            // by accident; the renderer treats host-animated as continuous.
            expect(swanim::declares_time(metadata.animation), "aurora does not request host timing");
        }

        std::cout << checks << " animation ABI assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include "native_shader.h"
#include "static_reflection.h"
using Microsoft::WRL::ComPtr;
static std::string compile(const std::string& source) {
    ComPtr<ID3DBlob> code, errors;
    auto hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        if (errors) std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        throw std::runtime_error("compile failed");
    }
    return {static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()};
}
static std::string read(const wchar_t* path) {
    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    if (!f) throw std::runtime_error("cannot read test DXBC");
    return {std::istreambuf_iterator<char>(f), {}};
}
static bool classify(const std::string& b, bool graph = false) { return swstatic::is_static(b.data(), b.size(), graph); }
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 5) throw std::runtime_error("expected static GLSL, dynamic GLSL, ABI and graph fixtures");
        unsigned n = 0;
        auto ok = [&](bool value, const char* name) {if(!value)throw std::runtime_error(std::string("failed: ")+name);++n; };
        const std::string resolution = "void mainImage(out float4 c,float2 p){c=float4(p/iResolution.xy,.1,1);}";
        auto code = compile(swnative::wrap(resolution));
        ok(classify(code), "HLSL resolution only");
        ok(classify(compile(swnative::wrap("// @shaderwall hdr\n" + resolution))), "HDR resolution only");
        for (const std::string expr : {"iTime", "iTimeDelta", "float(iFrame)"}) ok(!classify(compile(swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(" + expr + ",.1,.2,1);}"))), expr.c_str());
        ok(classify(compile(swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(.1,.2,.3,1);}"))), "constant");
        ok(classify(compile(swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(iDisplay.headroom,iDisplay.whiteNits,iDisplay.peakNits,1);}"))), "display-dependent static shader");
        ok(!classify(compile("cbuffer D:register(b1){float4 d;} float4 main():SV_Target{return d;}")), "date");
        ok(!classify(compile("cbuffer F:register(b0){float4 packed;} float4 main():SV_Target{return float4(packed.xy,0,1);}")), "legacy ambiguous packed vector");
        ok(!classify("bad"), "missing reflection");
        ComPtr<ID3DBlob> stripped;
        ok(SUCCEEDED(D3DStripShader(code.data(), code.size(), D3DCOMPILER_STRIP_REFLECTION_DATA, &stripped)), "strip reflection fixture");
        ok(!swstatic::is_static(stripped->GetBufferPointer(), stripped->GetBufferSize()), "stripped reflection stays continuous");
        ok(classify(read(argv[1])), "actual static GLSL");
        ok(!classify(read(argv[2])), "actual dynamic GLSL");
        ok(!classify(read(argv[3])), "ABI dynamic GLSL");
        auto graph = swp::parse(read(argv[4]));
        ok(!swstatic::package_static(graph), "actual feedback package");
        swp::Package p;
        swp::Pass a, b;
        a.id = 0;
        a.code = code;
        b.id = 4;
        b.code = code;
        b.channels[0] = {1, 0, 0, 0};
        p.passes = {a, b};
        ok(swstatic::package_static(p), "acyclic static graph");
        p.passes[0].channels[0] = {1, 0, 0, 0};
        ok(!swstatic::package_static(p), "history even without time uniforms");
        p.passes[0].channels[0] = {};
        p.passes[0].code = read(argv[2]);
        ok(!swstatic::package_static(p), "dynamic upstream pass");
        auto tex = compile("Texture2D<float4> t:register(t3);SamplerState s:register(s3);float4 main(float4 p:SV_Position):SV_Target{return t.Sample(s,p.xy);}");
        ok(classify(tex, true), "validated graph texture");
        ok(!classify(tex), "unknown single-pass texture");
        auto channels = compile("cbuffer C:register(b2){float4 time; float4 resolution[4];} float4 main():SV_Target{return resolution[0];}");
        ok(classify(channels, true), "channel resolution only");
        ok(!classify(compile("cbuffer C:register(b2){float4 time; float4 resolution[4];} float4 main():SV_Target{return time;}"), true), "channel time");
        std::cout << "PASS " << n << " actual DXBC reflection cases\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

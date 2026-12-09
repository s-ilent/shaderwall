#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <iostream>
#include <fstream>
#include "d3d12_device.h"
#include "dxc_reflection.h"
#include "graph_compile.h"
int main(int argc, char** argv) {
    try {
        bool hardware = false, debug = false;
        std::string emit;
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--hardware")
                hardware = true;
            else if (a == "--debug")
                debug = true;
            else if (a == "--emit" && i + 1 < argc)
                emit = argv[++i];
            else
                throw std::runtime_error("Unknown argument");
        }
        sw12::Device gpu(nullptr, !hardware, debug);
        auto caps = swdxc::capabilities(gpu.device.Get());
        std::cout << "SM=0x" << std::hex << caps.shaderModel << std::dec << " wave=" << caps.waves() << " native16=" << caps.fp16() << '\n';
        if (!caps.sm6()) throw std::runtime_error("Adapter lacks SM6.0");
        auto& dxc = swdxc::runtime();
        HRESULT reflectionProbe = E_FAIL;
        auto code = dxc.compile("float4 main(float4 p:SV_Position):SV_Target{return float4(1,0,1,1);}", "ps_6_0", L"main", &reflectionProbe);
        std::cout << "CreateReflection(DXC_OUT_REFLECTION): 0x" << std::hex << static_cast<unsigned long>(reflectionProbe) << std::dec << '\n';
        if (!swdxc::inspect(code).immutable) throw std::runtime_error("Static classification failed");
        auto dynamic = dxc.compile("cbuffer F:register(b0){float3 r;float t;} float4 main():SV_Target{return float4(t,0,0,1);}", "ps_6_0");
        if (swdxc::inspect(dynamic).immutable) throw std::runtime_error("Dynamic classification failed");
        auto reject = [&](const char* source) {auto invalid=dxc.compile(source,"ps_6_0");try{(void)swdxc::inspect(invalid);}catch(const std::exception&){return;}throw std::runtime_error("Invalid binding accepted"); };
        reject("cbuffer F:register(b0,space1){float t;} float4 main():SV_Target{return t;}");
        reject("Texture2D<float4> tex:register(t3); float4 main():SV_Target{return tex.Load(int3(0,0,0));}");
        reject("cbuffer F:register(b6){float t;} float4 main():SV_Target{return t;}");
        // Test the real native wrapper, including typed metadata and exposure.
        const std::string source = "// @shaderwall param float gain 1 0 2 \"Gain\"\nvoid mainImage(out float4 c,float2 p){c=float4(swParam_gain,0,1,1);}";
        const auto metadata = swcolor::authored_metadata(source);
        auto native = dxc.compile(swnative::wrap(source, metadata), "ps_6_0");
        const auto inspected = swdxc::inspect(native, &metadata.schema);
        if (!inspected.binding.parameters || !inspected.binding.exposure) throw std::runtime_error("Native wrapper metadata reflection failed");
        // Exercise the actual graph wrapper, cache namespace and input metadata.
        const auto graph = swg::parse_source(R"(
swg 1
param float gain 1 0 2 "Gain"
buffer A rgba16f size 8 8
pass A
// @shaderwall channel 0 buffer A nearest clamp
void mainImage(out float4 c,float2 p){c=swFetch(0,int2(p),0)+1;}
image
// @shaderwall channel 0 buffer A linear clamp
void mainImage(out float4 c,float2 p){c=float4(swSample(0,p/iResolution.xy).r*swParam_gain,swSize(0,0).x,iFrame,1);}
)");
        const auto cache = std::filesystem::temp_directory_path() / (L"ShaderWall-dxc-test-" + std::to_wstring(GetCurrentProcessId()));
        if (!std::filesystem::create_directory(cache)) throw std::runtime_error("Test cache directory already exists");
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() {
                std::error_code ec;
                std::filesystem::remove_all(path, ec);
            }
        } cleanup{cache};
        size_t hits = 0, misses = 0;
        const auto first = swgc::compile_cached(graph, "fixture", cache, swshader::Toolchain::Dxc, true, &hits, &misses);
        if (hits || misses != 2 || first.passes.size() != 2) throw std::runtime_error("DXIL graph cache miss accounting failed");
        for (const auto& pass : first.passes) {
            const auto r = swdxc::inspect(pass.code, &first.schema, &pass);
            swdxc::require_supported(r, gpu.device.Get());
            if (pass.id == 0 && r.immutable) throw std::runtime_error("DXIL feedback classified static");
            if (pass.id == 4 && !r.binding.parameters) throw std::runtime_error("DXIL packed metadata missing");
        }
        hits = misses = 0;
        const auto second = swgc::compile_cached(graph, "fixture", cache, swshader::Toolchain::Dxc, true, &hits, &misses);
        if (hits != 2 || misses || first.passes[0].code != second.passes[0].code || first.passes[1].code != second.passes[1].code) throw std::runtime_error("DXIL graph cache hit failed");
        for (const auto& f : std::filesystem::directory_iterator(cache)) {
            if (f.path().extension() != L".dxil") throw std::runtime_error("DXC cache namespace mismatch");
        }
        auto corrupt = std::filesystem::directory_iterator(cache)->path();
        {
            std::ofstream f(corrupt, std::ios::binary | std::ios::trunc);
            f << "invalid cache";
        }
        hits = misses = 0;
        (void)swgc::compile_cached(graph, "fixture", cache, swshader::Toolchain::Dxc, true, &hits, &misses);
        if (hits != 1 || misses != 1) throw std::runtime_error("DXIL cache corruption recovery failed");
        if (!emit.empty()) {
            auto write = [&](const std::string& suffix, const std::string& bytes) {std::ofstream f(emit+suffix,std::ios::binary);f.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));if(!f)throw std::runtime_error("DXIL export failed"); };
            write(".vs.dxil", dxc.compile(swnative::vertexSource, "vs_6_0"));
            write(".ps.dxil", dxc.compile(swnative::wrap("void mainImage(out float4 c,float2 p){c=float4(1,0,1,1);}"), "ps_6_0"));
        }
        std::cout << "DXC runtime compile, validation, reflection and ABI checks PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#pragma once
// Native graph compilation and caching.
//
// A .swg file is graph *source*: the passes are HLSL text, so the host compiles
// them itself with D3DCompile. That keeps the resident engine free of Python,
// glslangValidator, SPIRV-Cross and FXC, which is the whole point of the native
// format. Nothing here runs per frame: a compiled graph is cached on disk by a
// digest of everything that can change the bytecode, so selecting a wallpaper
// again reuses the previous result.
//
// Windows-only and included after the standard headers, like shader_source.h.
#include <d3dcompiler.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>
#include "graph_source.h"
#include "gt7_shader.h"
#include "native_shader.h"
#include "package.h"
#include "shader_container.h"
#include "shader_parameters.h"
#include "shader_toolchain.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_runtime.h"
#endif

namespace swgc {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

// Bump when the wrapper text or the compilation flags change so stale cached
// bytecode cannot outlive the ABI it was built against. Version 2 keys entries
// by the run-time toolchain, so one cache directory can hold FXC and DXC output
// without either being mistaken for the other.
inline constexpr const char* cacheSchema = "swg-cache-2";
inline constexpr size_t maxBytecode = 8u * 1024u * 1024u;

// Register contract, matching the executor's reflection expectations: b0 frame,
// b2 channel data, b7 display, b3 parameters and b4 cursor, and t3..t6 for the
// four channels. Graph-level metadata comes from swparam::hlsl.
inline std::string prefix(const swparam::Schema& schema, unsigned passes, bool hdrAuthored = false) {
    std::string s = R"(
struct GraphFrame {
    float3 res; float time;
    float delta; uint frame; float2 _padding;
};
cbuffer ShaderWall : register(b0) { GraphFrame iFrameData; };
// The members are named res/time/delta/frame so each macro body does not repeat
// the macro name it defines; a self-referential object-like macro never expands.
#define iResolution (iFrameData.res)
#define iTime (iFrameData.time)
#define iTimeDelta (iFrameData.delta)
#define iFrame (iFrameData.frame)
struct GraphChannels { float4 channel_time; float4 channel_resolution[4]; };
cbuffer SWChannels : register(b2) { GraphChannels sw_channels; };
// Exposed as macros only where the array-index form is legal. The indexed
// helpers below cover the cases where a cast expression cannot appear.
#define iChannelTime (float[4](sw_channels.channel_time.x,sw_channels.channel_time.y,sw_channels.channel_time.z,sw_channels.channel_time.w))
inline float3 swChannelRes(int i) { return sw_channels.channel_resolution[i].xyz; }
// Channel textures and samplers. A converted pass may reference these directly
// (the offline translator names them iChannelN and _iChannelN_sampler), so the
// registers the executor binds are declared once here rather than per pass.
Texture2D<float4> iChannel0 : register(t3);
Texture2D<float4> iChannel1 : register(t4);
Texture2D<float4> iChannel2 : register(t5);
Texture2D<float4> iChannel3 : register(t6);
SamplerState _iChannel0_sampler : register(s3);
SamplerState _iChannel1_sampler : register(s4);
SamplerState _iChannel2_sampler : register(s5);
SamplerState _iChannel3_sampler : register(s6);
// Presentation target. Declared here because the offline translator's HLSL reads
// it directly for exposure and HDR decisions.
struct GraphDisplayInfo {
    float whiteNits; float peakNits; float headroom; uint hdr;
    uint preview; uint _encoding; uint _lutDomain; uint _wallpaperExposureBits;
};
cbuffer SWDisplay : register(b7) { GraphDisplayInfo iDisplay; };
// Cursor at b4. The graph ABI validates this buffer as a single packed slot, so
// it is declared as the uint4/float2+2u layout the host writes and exposed to a
// converted body through the individual fields.
cbuffer SWCursor : register(b4) {
    uint4 swCursorSlot;
};
#define iCursor (asfloat(swCursorSlot.xy))
#define iCursorValid (swCursorSlot.z)
#define iCursorButtons (swCursorSlot.w)
uint2 spvTextureSize(Texture2D<float4> Tex, uint Level, out uint Param) {
    uint2 ret;
    Tex.GetDimensions(Level, ret.x, ret.y, Param);
    return ret;
}
uint3 spvTextureSize(Texture2D<float4> Tex, uint Level) {
    uint2 ret; uint param;
    Tex.GetDimensions(Level, ret.x, ret.y, param);
    return uint3(ret, 1);
}
// Shadertoy-style sampling. A converted pass names the channel rather
// than the register, so the helper resolves which one to bind.
float4 swSample(int ch, float2 uv) {
    if (ch == 0) return iChannel0.Sample(_iChannel0_sampler, uv);
    if (ch == 1) return iChannel1.Sample(_iChannel1_sampler, uv);
    if (ch == 2) return iChannel2.Sample(_iChannel2_sampler, uv);
    return iChannel3.Sample(_iChannel3_sampler, uv);
}
float4 swSampleLod(int ch, float2 uv, float lod) {
    if (ch == 0) return iChannel0.SampleLevel(_iChannel0_sampler, uv, lod);
    if (ch == 1) return iChannel1.SampleLevel(_iChannel1_sampler, uv, lod);
    if (ch == 2) return iChannel2.SampleLevel(_iChannel2_sampler, uv, lod);
    return iChannel3.SampleLevel(_iChannel3_sampler, uv, lod);
}
float4 swFetch(int ch, int2 p, int lod) {
    if (ch == 0) return iChannel0.Load(int3(p, lod));
    if (ch == 1) return iChannel1.Load(int3(p, lod));
    if (ch == 2) return iChannel2.Load(int3(p, lod));
    return iChannel3.Load(int3(p, lod));
}
// Channel extents. The macro form cannot be indexed inside a function body, so
// the helper reads the constant buffer directly.
float2 swSize(int ch, int lod) {
    return sw_channels.channel_resolution[ch + 0 * lod].xy;
}
float3 swSRGBToLinear(float3 c) {
    c = saturate(c);
    return lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(float3(0.04045, 0.04045, 0.04045), c));
}
float3 swLinearToSRGB(float3 c) {
    c = max(c, 0);
    return lerp(12.92 * c, 1.055 * pow(c, 1.0 / 2.4) - 0.055, step(float3(0.0031308, 0.0031308, 0.0031308), c));
}
// Wallpaper exposure is presentation state the host owns; a converted Image pass
// may apply it before the executor presents the result.
float swExposureGain() {
    return 1.0 + asfloat(iDisplay._wallpaperExposureBits);
}
)";
    // The SWP converter baked the SDR encode into the Image pass, and the graph executor presents
    // whatever that pass returns. Delegate to the native wrapper's presentation so a converted
    // Image pass, and a graph that calls this from a converted body, cannot diverge from the
    // single-pass result. The local copy this replaces had no PQ branch, so an SDR-authored graph
    // on a PQ surface received the sRGB encode instead of ST2084.
    s += swcolor::pqLibrary;
    s += swnative::linearPresentLibrary;
    s += R"(
float3 swPresentSDRLinearLook(float3 rgb) { return swPresentLinearSDR(rgb); }
)";
    // An HDR-authored graph's Image pass applied the LUT presentation itself, and the graph
    // executor presents the raw Image result. Reuse the same LUT library the single-pass HDR
    // wrapper builds so the two agree exactly.
    if (hdrAuthored) {
        s += swnative::lut_library(swcolor::Gamut::Rec709);
    }
    // The graph ABI packs parameters into uint4 slots that reflection validates.
    // Each swParam_<key> is a view of its slot, so a converted body reads the
    // same names the single-pass wrapper uses.
    s += swparam::hlsl_packed(schema);
    if (!schema.parameters.empty()) {
        s += "// Parameter views. The slot layout is the wire format; see swparam::packed_read.\n";
        for (size_t i = 0; i < schema.parameters.size(); ++i) {
            s += "#define swParam_" + schema.parameters[i].key + " (" + swparam::packed_read(schema, i) + ")\n";
        }
    }
    return s;
}

// The body contract is mainImage(out float4 c, float2 p), identical to the native
// wrapper, so a converted pass keeps familiar structure. Buffers keep the
// Shadertoy logical row order the recorder produced; the Image pass is flipped
// when it presents.
//
// An HDR-authored Image pass must apply the same LUT presentation the SWP
// converter baked into its entry point, or the graph would present raw scene
// radiance. The SDR encode is applied inside the body, where the translated code
// already had it, so it is not repeated here.
inline std::string suffix(unsigned id, bool hdrAuthored = false) {
    std::string s;
    if (id == 4) {
        s = "\nfloat4 main_ps(float4 p: SV_Position) : SV_Target {\n"
            "    float4 c = float4(0,0,0,1);\n"
            "    mainImage(c, float2(p.x, iResolution.y - p.y));\n";
        if (hdrAuthored)
            s += "    c = float4(swPresentHDR(c.rgb * swExposureGain()), 1);\n";
        s += "    return c;\n}\n";
        return s;
    }
    return "\nfloat4 main_ps(float4 p: SV_Position) : SV_Target {\n"
           "    float4 c = float4(0,0,0,1);\n"
           "    mainImage(c, float2(p.x, p.y));\n"
           "    return c;\n}\n";
}

inline std::string wrap_pass(const swparam::Schema& schema, const swg::PassDecl& pass, bool hdrAuthored = false) {
    // HLSL's #line takes a single line number; the translator's "N file" form is
    // a GLSL spelling and D3DCompile rejects it.
    return prefix(schema, static_cast<unsigned>(pass.body.size()), hdrAuthored) + "\n#line 1\n" + pass.body + "\n#line 1\n" + suffix(pass.id, hdrAuthored);
}

struct CompileError : std::runtime_error {
    CompileError(const std::string& what, std::string target) : std::runtime_error(what), pass(std::move(target)) {}
    std::string pass;
};

// The toolchain is chosen by the caller from the renderer that will draw the
// graph, so the same executable can compile DXIL for Direct3D 12 and DXBC for
// Direct3D 11.
inline std::string compile_pass(const std::string& source, const std::string& passName, swshader::Toolchain toolchain) {
    if (toolchain == swshader::Toolchain::Dxc) {
#ifdef SW_DXC_EXPERIMENT
        try {
            return swdxc::runtime().compile(source, "ps_6_0", L"main_ps");
        } catch (const std::exception& e) {
            throw CompileError("Graph pass " + passName + " failed to compile: " + e.what(), passName);
        }
#else
        throw CompileError("Graph pass " + passName + " needs the DXC runtime, which this build does not contain", passName);
#endif
    }
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main_ps", "ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        std::string text;
        if (errors) text.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        throw CompileError("Graph pass " + passName + " failed to compile: " + text, passName);
    }
    std::string bytes(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
    // Both containers start with the DXBC magic, so classify rather than sniff.
    if (swshader::container(bytes) != swshader::Container::Dxbc) throw std::runtime_error("Graph compiler did not return DXBC");
    if (bytes.size() > maxBytecode) throw std::runtime_error("Graph pass bytecode exceeds 8 MiB");
    return bytes;
}

// Compile every pass and return a package the executor can consume directly.
inline swp::Package compile(const swg::GraphSource& graph, swshader::Toolchain toolchain) {
    auto package = swg::build(graph);
    for (auto& p : package.passes) {
        const auto decl = std::find_if(graph.passes.begin(), graph.passes.end(),
            [&](const swg::PassDecl& d) { return d.id == p.id; });
        const auto text = wrap_pass(graph.schema, *decl, graph.hdr);
        const std::string label = p.id == 4 ? std::string("Image") : std::string(1, static_cast<char>('A' + p.id));
        p.code = compile_pass(text, label, toolchain);
    }
    return package;
}

// --- Disk cache -------------------------------------------------------------
// A bundled graph is compiled once, then reloaded from disk. The key covers the
// wrapped source (which already includes the schema and the wrapper text), the
// target and flags, and an explicit schema version, so changing any of them
// invalidates the entry rather than reusing bytecode built against an older ABI.
inline uint64_t fnv1a(const char* data, size_t size, uint64_t seed = 1469598103934665603ull) {
    uint64_t h = seed;
    for (size_t i = 0; i < size; ++i) {
        h ^= static_cast<unsigned char>(data[i]);
        h *= 1099511628211ull;
    }
    return h;
}

inline std::string hex64(uint64_t v) {
    static const char digits[] = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; --i) {
        s[size_t(i)] = digits[v & 0xF];
        v >>= 4;
    }
    return s;
}

inline std::string cache_key(const std::string& wrapped, swshader::Toolchain toolchain) {
    std::string header = std::string(cacheSchema) + "|";
    if (toolchain == swshader::Toolchain::Dxc) {
#ifdef SW_DXC_EXPERIMENT
        header += swdxc::cache_identity("ps_6_0", "main_ps");
#else
        throw std::runtime_error("DXC graph cache requested without the DXC runtime");
#endif
    } else
        header += "ps_5_0|strict|opt3|";
    return hex64(fnv1a(header.data(), header.size())) + hex64(fnv1a(wrapped.data(), wrapped.size()));
}

// A missing, unreadable or truncated entry is a miss rather than an error: the
// cache is an optimisation, never the source of truth.
inline bool read_cached(const fs::path& file, std::string& code, swshader::Toolchain toolchain) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return false;
    const auto size = fs::file_size(file, ec);
    if (ec || size < 32 || size > maxBytecode) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    code.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    // Both containers carry the DXBC magic, so the cached bytes are classified
    // rather than sniffed, and an entry for the other toolchain is a miss.
    if (toolchain == swshader::Toolchain::Dxc) {
#ifdef SW_DXC_EXPERIMENT
        if (swshader::container(code) != swshader::Container::Dxil) return false;
        try {
            swdxc::runtime().validate(code);
            return true;
        } catch (const std::exception&) {
            return false;
        }
#else
        return false;
#endif
    }
    return swshader::container(code) == swshader::Container::Dxbc;
}

// Replace atomically so a crash mid-write cannot leave a half entry behind.
inline void write_cached(const fs::path& file, const std::string& code) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    auto temp = file;
    temp += L".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out.write(code.data(), static_cast<std::streamsize>(code.size()));
        if (!out) {
            out.close();
            fs::remove(temp, ec);
            return;
        }
    }
    fs::rename(temp, file, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(file, ignored);
        fs::rename(temp, file, ignored);
    }
}

// Compile, consulting and populating the cache. An empty cacheDir disables it.
inline swp::Package compile_cached(const swg::GraphSource& graph, const std::string& graphId, const fs::path& cacheDir,
    swshader::Toolchain toolchain, bool allowCache = true, size_t* hits = nullptr, size_t* misses = nullptr) {
    auto package = swg::build(graph);
    for (auto& p : package.passes) {
        const auto decl = std::find_if(graph.passes.begin(), graph.passes.end(),
            [&](const swg::PassDecl& d) { return d.id == p.id; });
        const auto text = wrap_pass(graph.schema, *decl, graph.hdr);
        const std::string label = p.id == 4 ? std::string("Image") : std::string(1, static_cast<char>('A' + p.id));
        fs::path file;
        if (allowCache && !cacheDir.empty()) {
            file = cacheDir / (graphId + "-" + std::to_string(p.id) + "-" + cache_key(text, toolchain) + (toolchain == swshader::Toolchain::Dxc ? ".dxil" : ".dxbc"));
            if (read_cached(file, p.code, toolchain)) {
                if (hits) ++*hits;
                continue;
            }
        }
        p.code = compile_pass(text, label, toolchain);
        if (misses) ++*misses;
        if (!file.empty()) write_cached(file, p.code);
    }
    return package;
}

} // namespace swgc

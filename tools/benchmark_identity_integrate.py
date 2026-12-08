#!/usr/bin/env python3
"""Emit a fail-closed integration diff against the current native checkout."""
import argparse
import difflib
from pathlib import Path


def once(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'expected exactly one anchor: {old!r}, got {s.count(old)}')
    return s.replace(old, new, 1)


def renderer(s):
    s = once(s, '#include "static_reflection.h"', '#include "static_reflection.h"\n#include "benchmark_identity.h"')
    s = once(s, '    check(hr, "shader compile");\n    return blob;', '    check(hr, "shader compile");\n    if (swbench::active && std::string_view(target) == "vs_5_0") swbench::vertex(blob->GetBufferPointer(), blob->GetBufferSize());\n    return blob;')
    s = once(s, '        classify(swstatic::is_static(prepared.data(), prepared.size(), false, bindings.parameters));', '        classify(swstatic::is_static(prepared.data(), prepared.size(), false, bindings.parameters));\n        swbench::pixel(prepared);')
    s = once(s, '            classify(isStatic);\n            return;', '            classify(isStatic);\n            swbench::graph(parsed);\n            return;')
    return once(s, '        classify(swstatic::is_static(bytecode.data(), bytecode.size()));', '        classify(swstatic::is_static(bytecode.data(), bytecode.size()));\n        swbench::pixel(bytecode);')


def d3d12(s):
    s = once(s, '#include "d3d12_surface.h"', '#include "d3d12_surface.h"\n#include "benchmark_identity.h"')
    s = once(s, '        pixel.swap(code);', '        pixel.swap(code);\n        swbench::pixel(pixel);')
    s = once(s, '            graph = std::move(next);', '            graph = std::move(next);\n            swbench::graph(package);')
    return s


def main_cpp(s):
    s = once(s, '                if (p.kind != "idle") {\n                    r = makeRenderer(p.scale);', '''                if (p.kind != "idle") {
                    // Each active phase captures the exact bytecode submitted to PSO/shader creation.
                    auto identityPath = prefix;
                    identityPath += L"-identity-" + std::to_wstring(phase);
                    wchar_t captureFlag[2]{};
                    swbench::Scope identity(identityPath, GetEnvironmentVariableW(L"SHADERWALL_BENCH_IDENTITY", captureFlag, 2) == 1 && captureFlag[0] == L'1');
                    r = makeRenderer(p.scale);
#ifdef SW_D3D12_EXPERIMENT
                    swbench::vertex(r->vertex.data(), r->vertex.size());
#endif
                    if (swbench::active) {
                        swbench::record("adapter.txt", std::to_string(r->desc.AdapterLuid.HighPart) + ":" + std::to_string(r->desc.AdapterLuid.LowPart));
                        swbench::record("monitor.txt", fs::path(monitor.name).u8string());
                        swbench::record("extent.txt", std::to_string(r->w) + "x" + std::to_string(r->h));
                    }''')
    s = once(s, '                        r->load_prepared(*benchmarkSource, settings.parameters);\n                    show();', '                        r->load_prepared(*benchmarkSource, settings.parameters);\n                    swbench::record("display.bin", {reinterpret_cast<const char*>(&r->displayInfo), sizeof(r->displayInfo)});\n                    show();')
    s = once(s, '                    if (p.kind == "solid")\n                        r->load_text("void mainImage(out float4 c,float2 p){c=float4(.025,.045,.065,1);}");', '''                    if (swbench::active) {
                        swbench::record("wrapped-vs.hlsl", swnative::vertexSource);
                        if (p.kind == "solid") {
                            const std::string solid = "void mainImage(out float4 c,float2 p){c=float4(.025,.045,.065,1);}";
                            swbench::record("wrapped-4.hlsl", swnative::wrap(solid, swcolor::authored_metadata(solid)));
                        } else if (benchmarkSource->type == shader_source::Kind::Hlsl) {
                            swbench::record("wrapped-4.hlsl", swnative::wrap(benchmarkSource->source, swcolor::authored_metadata(benchmarkSource->source)));
                        } else if (benchmarkSource->type == shader_source::Kind::Graph) {
                            const auto source = swg::parse_source(benchmarkSource->source);
                            for (const auto& pass : source.passes)
                                swbench::record("wrapped-" + std::to_string(pass.id) + ".hlsl", swgc::wrap_pass(source.schema, pass, source.hdr));
                        }
                    }
                    if (p.kind == "solid")
                        r->load_text("void mainImage(out float4 c,float2 p){c=float4(.025,.045,.065,1);}");''')
    return s


def generate(root):
    out = []
    for path, transform in [('src/renderer.h', renderer), ('src/d3d12_single.h', d3d12), ('src/main.cpp', main_cpp)]:
        old = (root/path).read_text(encoding='utf-8')
        new = transform(old)
        out.extend(difflib.unified_diff(old.splitlines(True), new.splitlines(True), 'a/'+path, 'b/'+path))
    return ''.join(out)

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--repo', type=Path, default=Path.cwd())
    args = p.parse_args()
    try:
        print(generate(args.repo), end='')
    except (OSError, ValueError) as e:
        p.exit(1, str(e)+'\n')

#!/usr/bin/env python3
"""Emit an integration diff; do not edit the checkout. Fail closed on drift."""
import difflib
from pathlib import Path
import sys


def one(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'Expected one anchor, found {s.count(old)}: {old!r}')
    return s.replace(old, new)


def policy(s):
    s = one(s, '    const void* target = nullptr;', '''    const void* target = nullptr;
    const void* graph = nullptr;
    unsigned parity = 0;''')
    return one(s, 'timing == b.timing && target == b.target;', 'timing == b.timing && target == b.target && graph == b.graph && parity == b.parity;')


def timing(s):
    if "void resume_fixed(" in s: raise ValueError("Graph replay timing already integrated")
    return one(s, '    int start_fixed(ID3D12GraphicsCommandList* list, UINT index) {', '''    // Poll clears the metadata, but replay still resolves the recorded pass pairs.
    void resume_fixed(UINT index, unsigned passMask) {
        if (!available(index) || (passMask & ~31u)) throw std::logic_error("Invalid graph replay timestamp slot");
        slots[index].passMask = passMask;
    }
    int start_fixed(ID3D12GraphicsCommandList* list, UINT index) {''')


def graph(s):
    s = one(s, '#include "d3d12_graph_texture.h"', '#include "d3d12_graph_texture.h"\n#include "d3d12_graph_replay_policy.h"')
    s = one(s, '    bool initialized = false;', '    bool initialized = false, hasHistory = false;')
    s = one(s, '                b.history = plan[p.id].history;', '                b.history = plan[p.id].history;\n                hasHistory |= b.history;')
    s = one(s, '    void record(ID3D12GraphicsCommandList* list, UINT slot, swgraph::Frame input, D3D12_CPU_DESCRIPTOR_HANDLE image,', '''    bool replay_initialized() const noexcept { return initialized; }
    unsigned replay_parity() const noexcept { return graph_replay_parity(hasHistory, frame); }
    unsigned replay_pass_mask() const noexcept {
        unsigned mask = 0;
        for (unsigned i = 0; i < ids.size(); ++i) if (ids[i]) mask |= 1u << i;
        return mask;
    }
    // A null list is a constants-only update for a matching, already-recorded
    // slot/parity. The caller must have verified the cache key and slot fence.
    void refresh_replay(UINT slot, swgraph::Frame input, const swcolor::DisplayInfo& display,
        const std::vector<swparam::Slot>& values, swparam::Cursor cursor) {
        if (!initialized) throw std::logic_error("Uninitialized graph replay");
        record(nullptr, slot, input, {}, display, values, cursor, nullptr);
    }
    void record(ID3D12GraphicsCommandList* list, UINT slot, swgraph::Frame input, D3D12_CPU_DESCRIPTOR_HANDLE image,''')
    s = one(s, '                    gpu.device->CopyDescriptorsSimple(1, descriptors.cpu(base + i), t->srv.cpu(0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);', '                    if (list) gpu.device->CopyDescriptorsSimple(1, descriptors.cpu(base + i), t->srv.cpu(0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);')
    s = one(s, '                } else\n                    null_srv(base + i);', '                } else if (list)\n                    null_srv(base + i);')
    s = one(s, '            for (UINT i = 0; i < 2; ++i) {\n                if (p.binding.lut', '            for (UINT i = 0; list && i < 2; ++i) {\n                if (p.binding.lut')
    # Keep all channel resolution/time calculations and constant writes identical.
    # Publish each output's CPU-side time in pass order on both paths.
    s = one(s, '            if (dest) graph_transition(list, dest->texture.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);', '''            if (!list) {
                if (dest) dest->time = input.t;
                continue;
            }
            if (dest) graph_transition(list, dest->texture.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);''')
    return s


def single(s):
    s = one(s, '''        std::shared_ptr<Timing> timing;
    };
    std::array<Recorded, Surface::count> recorded{};''', '''        std::shared_ptr<Timing> timing;
        std::shared_ptr<Graph12> graph;
    };
    std::array<Recorded, Surface::count> recorded{};''')
    s = one(s, '    bool replayEnabled = replay_requested();', '''    bool replayEnabled = replay_requested();
    bool graphReplayEnabled = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_GRAPH_REPLAY", value, 2) == 1 && value[0] == L'1';
    }();
    uint64_t graphReplayRecords = 0, graphReplayHits = 0, graphReplayFallbacks = 0;''')
    s = one(s, '        profile.report();', '''        if (graphReplayEnabled && (graphReplayRecords || graphReplayHits || graphReplayFallbacks))
            std::cout << "D3D12 graph replay: recorded=" << graphReplayRecords << " reused=" << graphReplayHits
                      << " fallback=" << graphReplayFallbacks << '\\n';
        profile.report();''')
    s = one(s, '''        const bool cacheable = replayEnabled && !graph && pipeline && !bake && (!timed || timing->available(index));
        const ReplayKey key{pipeline.get(), lut.get(), timed ? timing.get() : nullptr, back};''', '''        const bool queryAvailable = !timed || timing->available(index);
        const bool graphCandidate = graph && graph_replay_eligible(graphReplayEnabled, graph->replay_initialized(), bake, queryAvailable);
        const bool cacheable = graphCandidate || (replayEnabled && !graph && pipeline && !bake && queryAvailable);
        const ReplayKey key{pipeline.get(), lut.get(), timed ? timing.get() : nullptr, back,
            graph.get(), graph ? graph->replay_parity() : 0u};''')
    s = one(s, '''            update_native_constants(index, data);
        } else {''', '''            if (graph) {
                const swgraph::Frame input{data.w, data.h, data.z, data.t, data.dt, data.frame, {0, 0}};
                graph->refresh_replay(index, input, displayInfo, values, cursor);
                if (timed) timing->resume_fixed(index, graph->replay_pass_mask());
            } else {
                update_native_constants(index, data);
            }
        } else {''')
    s = one(s, '                cache.pipeline = pipeline;', '                cache.pipeline = pipeline;\n                cache.graph = graph;')
    s = one(s, '            if (graph && timed) slot = timing->start(list);', '            if (graph && timed) slot = cacheable ? timing->start_fixed(list, index) : timing->start(list);')
    s = one(s, '''        if (cacheable) {
            if (reuse)
                ++replayHits;
            else {
                cache.policy.recorded(key);
                ++replayRecords;
            }
        } else {
            leases.submitted(index, last);
            if (replayEnabled) ++replayFallbacks;
        }''', '''        if (cacheable) {
            if (reuse) {
                if (graph) ++graphReplayHits;
                else ++replayHits;
            } else {
                cache.policy.recorded(key);
                if (graph) ++graphReplayRecords;
                else ++replayRecords;
            }
        } else {
            leases.submitted(index, last);
            if (graph && graphReplayEnabled) ++graphReplayFallbacks;
            else if (replayEnabled) ++replayFallbacks;
        }''')
    return s


def native(s):
    # Extend the existing three-way graph test with a replay mode. Its numeric
    # reference covers self/later feedback, earlier current-frame reads, mips,
    # iFrame and channelTime; all remain required on each replayed execution.
    s = one(s, '        bool hardware = false, debug = false;', '        bool hardware = false, debug = false, replay = false, gbv = false;')
    s = one(s, '            else if (arg == "--debug")\n                debug = true;', '''            else if (arg == "--debug")
                debug = true;
            else if (arg == "--graph-replay")
                replay = true;
            else if (arg == "--gpu-validation")
                gbv = debug = true;''')
    s = one(s, '        sw12::Device gpu(nullptr, !hardware, debug);', '''        if (gbv) {
            ComPtr<ID3D12Debug> layer;
            require(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "Graph debug layer");
            layer->EnableDebugLayer();
            ComPtr<ID3D12Debug1> extended;
            require(layer.As(&extended), "Graph GPU validation");
            extended->SetEnableGPUBasedValidation(TRUE);
        }
        sw12::Device gpu(nullptr, !hardware, debug && !gbv);''')
    s = one(s, '        sw12::Frame cmd(gpu);', '''        std::array<std::unique_ptr<sw12::Frame>, 2> commands{
            std::make_unique<sw12::Frame>(gpu), std::make_unique<sw12::Frame>(gpu)};
        std::array<bool, 2> cached{};
        unsigned replayHits = 0;''')
    s = one(s, '''            expect(cmd.begin(gpu), "Graph command slot");
            auto* list = cmd.list.Get();''', '''            const UINT slot = f % 2;
            auto& cmd = *commands[slot];
            const bool hit = replay && cached[slot];
            int query = -1;
            if (hit) {
                expect(gpu.completed() >= cmd.last && graph.replay_parity() == slot, "Graph replay parity/fence");
                graph.refresh_replay(slot, data, display, {}, {});
                timing.resume_fixed(slot, graph.replay_pass_mask());
                query = static_cast<int>(slot);
            } else {
            expect(cmd.begin(gpu), "Graph command slot");
            auto* list = cmd.list.Get();''')
    s = one(s, '            const int query = timing.start(list);', '            query = replay ? timing.start_fixed(list, slot) : timing.start(list);')
    s = one(s, '''            const auto fence = cmd.submit(gpu);
            graph.submitted(fence);''', '''            } // recording
            const auto fence = hit ? cmd.replay(gpu) : cmd.submit(gpu);
            if (hit) ++replayHits;
            // Frame zero includes initialization and is never reusable.
            if (replay && f) cached[slot] = true;
            graph.submitted(fence);''')
    s = one(s, '        expect(timedFrames == 6 && timedPasses == 18 && timing.rejected == 0, "Graph timestamps missing");', '''        expect(timedFrames == 6 && timedPasses == 18 && timing.rejected == 0, "Graph timestamps missing");
        if (replay) expect(replayHits == 3, "Expected three feedback replay hits");''')
    # Format the recorded section without touching other blocks.
    start = s.index('            expect(cmd.begin(gpu), "Graph command slot");')
    end = s.index('            } // recording', start)
    s = s[:start] + ''.join('    '+line if line.strip() else line for line in s[start:end].splitlines(True)) + s[end:]
    # Existing debug test accepts warnings, but the new replay gate must not.
    s = one(s, 'expect(m->Severity != D3D12_MESSAGE_SEVERITY_ERROR && m->Severity != D3D12_MESSAGE_SEVERITY_CORRUPTION, m->pDescription);', 'expect(m->Severity > D3D12_MESSAGE_SEVERITY_WARNING, m->pDescription);')
    return s


def app_test(s):
    if "b.graphReplayEnabled = true;" in s: raise ValueError("Graph replay app test already integrated")
    # The old test continues checking graph fallback with the new switch off.
    s = one(s, '            b.replayEnabled = true;', '            b.replayEnabled = true;\n            a.graphReplayEnabled = b.graphReplayEnabled = false;')
    s = one(s, '            expect(b.replayFallbacks == beforeGraph + 2 && b.replayRecords == hdrRecords, "Graph unexpectedly used single-pass replay");', '''            expect(b.replayFallbacks == beforeGraph + 2 && b.replayRecords == hdrRecords, "Graph unexpectedly used single-pass replay");
            // Non-history graph: a single offscreen slot can replay every frame.
            b.graphReplayEnabled = true;
            a.load_prepared(graph);
            b.load_prepared(graph);
            for (uint32_t i = 0; i < 8; ++i) compare(i, -1);
            expect(b.graphReplayFallbacks == 1 && b.graphReplayRecords == 1 && b.graphReplayHits == 6,
                "Graph replay initialization or cache hits wrong");
            // New graph with self feedback: one offscreen slot alternates parity,
            // so every eligible execution must record, never reuse the wrong target.
            graph.graphPackage.passes[0].channels[0] = {1, 0, 0, 0};
            const char* feedback = "Texture2D<float4> a:register(t3);float4 main():SV_Target{return a.Load(int3(0,0,0))*.5+float4(.125,0,0,.5);}";
#ifdef SW_DXC_EXPERIMENT
            graph.graphPackage.passes[0].code = swdxc::runtime().compile(feedback, "ps_6_0");
#else
            graph.graphPackage.passes[0].code = sw12::compile_bytes(feedback, "ps_5_0");
#endif
            a.load_prepared(graph);
            b.load_prepared(graph);
            for (uint32_t i = 0; i < 8; ++i) compare(i, -1);
            expect(b.graphReplayHits == 6 && b.graphReplayRecords == 8 && b.graphReplayFallbacks == 2,
                "Feedback parity mismatch reused a stale list");''')
    return s


def build(s):
    if '"d3d12_graph_replay_policy_test"' in s: raise ValueError("Graph replay test already registered")
    old = '        testProgram(b, target, optimize, .{\n            .name = "d3d12_native_layout_test",'
    return one(s, old, '''        testProgram(b, target, optimize, .{
            .name = "d3d12_graph_replay_policy_test",
            .out_name = "d3d12_graph_replay_policy_test.exe",
            .sources = &.{"tests/d3d12_graph_replay_policy_test.cpp"},
        });
'''+old)


TRANSFORMS = {'src/d3d12_replay_policy.h': policy, 'src/d3d12_timing.h': timing,
              'src/d3d12_graph.h': graph, 'src/d3d12_single.h': single,
              'tests/d3d12_graph_test.cpp': native, 'tests/d3d12_replay_test.cpp': app_test,
              'build.zig': build}


def main():
    patches = []
    for name, transform in TRANSFORMS.items():
        old = Path(name).read_text(encoding='utf-8')
        new = transform(old)
        patches.extend(difflib.unified_diff(old.splitlines(True), new.splitlines(True), 'a/'+name, 'b/'+name))
    sys.stdout.write(''.join(patches))


if __name__ == '__main__':
    main()

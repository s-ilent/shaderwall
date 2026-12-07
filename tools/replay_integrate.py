#!/usr/bin/env python3
"""Generate a checked patch against the integrated D3D12 branch. No files modified."""
import difflib
import pathlib
import sys


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Expected unique anchor, found {text.count(old)}: {old[:100]!r}')
    return text.replace(old, new, 1)


def device(s):
    s = replace(s, '#include "hdr_output.h"', '#include "hdr_output.h"\n#include "d3d12_replay_policy.h"')
    s = replace(s, '    bool dead = false;', '    bool dead = false, executable = false;')
    s = replace(s, '        if (dead || recording || gpu.completed() < last) return false;', '        if (!replay_ready(gpu.completed(), last, recording, dead)) return false;\n        executable = false;')
    s = replace(s, '''        require(list->Close(), "D3D12 list close");
        ID3D12CommandList* lists[]{list.Get()};
        gpu.queue->ExecuteCommandLists(1, lists);
        recording = false;''', '''        require(list->Close(), "D3D12 list close");
        recording = false;
        executable = true;
        return execute(gpu);
    }
    // Do not reset either object: the closed list and allocator storage are
    // still valid. The caller must protect mutable resource contents as well.
    uint64_t replay(Device& gpu) {
        if (!executable || !replay_ready(gpu.completed(), last, recording, dead))
            throw std::runtime_error("D3D12 replay slot not ready");
        return execute(gpu);
    }
    void discard(Device& gpu) {
        if (!begin(gpu)) throw std::runtime_error("D3D12 discard slot not ready");
        require(list->Close(), "D3D12 discard close");
        recording = false;
    }
  private:
    uint64_t execute(Device& gpu) {
        ID3D12CommandList* lists[]{list.Get()};
        gpu.queue->ExecuteCommandLists(1, lists);''')
    return s


def timing(s):
    if "int start_fixed(" in s:
        raise ValueError("Replay timing already integrated")
    return replace(s, '    int start(ID3D12GraphicsCommandList* list) {', '''    // A recorded list has fixed query indices. A completed but unconsumed
    // sample is still occupied; do not overwrite it on replay.
    bool available(UINT index) const noexcept {
        return valid && index < count && !slots[index].fence;
    }
    int start_fixed(ID3D12GraphicsCommandList* list, UINT index) {
        if (!available(index)) throw std::logic_error("D3D12 replay timing slot occupied");
        slots[index].passMask = 0;
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index * queriesPerSlot);
        return static_cast<int>(index);
    }
    int start(ID3D12GraphicsCommandList* list) {''')


def renderer(s):
    return replace(s, '''            ctx->Draw(3, 0);
            inputs.unbind(ctx.Get());
            if (lutBound) swcolor::DisplayLut::unbind(ctx.Get());
            if (slot) timing->end(ctx.Get(), slot);''', '''            ctx->Draw(3, 0);
            if (slot) timing->end(ctx.Get(), slot);
            inputs.unbind(ctx.Get());
            if (lutBound) swcolor::DisplayLut::unbind(ctx.Get());''')


def single(s):
    s = replace(s, '#include "d3d12_preview_policy.h"', '#include "d3d12_preview_policy.h"\n#include "d3d12_replay_policy.h"')
    s = replace(s, '    FrameLeases<InFlight, Surface::count> leases;', '''    FrameLeases<InFlight, Surface::count> leases;
    struct Recorded {
        ReplayPolicy policy;
        // Hold the exact recorded resources even between executions. Reset the
        // command list before releasing these references.
        std::shared_ptr<Pipeline> pipeline;
        std::shared_ptr<Lut> lut;
        std::shared_ptr<Timing> timing;
    };
    std::array<Recorded, Surface::count> recorded{};
    static bool replay_requested() noexcept {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SHADERWALL_D3D12_REPLAY", value, 2) == 1 && value[0] == L'1';
    }
    bool replayEnabled = replay_requested();
    uint64_t replayRecords = 0, replayHits = 0, replayFallbacks = 0;
    void discard_recorded() {
        // Caller has drained the queue. A swapchain replacement must not keep
        // executable lists referencing the old backbuffers.
        for (UINT i = 0; i < recorded.size(); ++i) {
            if (!recorded[i].policy.valid) continue;
            frames[i]->discard(gpu);
            recorded[i] = {};
        }
    }''')
    s = replace(s, '        if (mapped) upload->Unmap(0, nullptr);', '''        if (replayEnabled && (replayRecords || replayHits || replayFallbacks))
            std::cout << "D3D12 replay: recorded=" << replayRecords << " reused=" << replayHits
                      << " fallback=" << replayFallbacks << '\\n';
        if (mapped) upload->Unmap(0, nullptr);''')
    s = replace(s, '''        // Signal after the last Present, not merely after the last draw.
        if (submittedWork) gpu.wait(gpu.signal());
        collect_completed();''', '''        // Signal after the last Present, not merely after the last draw.
        if (submittedWork) gpu.wait(gpu.signal());
        collect_completed();
        discard_recorded();''')
    # Extract native constant updates so the same ABI is used for both paths.
    begin = '            float date[4]{};'
    end = '            if (lut && !bake) lut->bind_heap(list);'
    if s.count(begin) != 1 or s.count(end) != 1:
        raise ValueError('Native constants anchors changed')
    i, j = s.index(begin), s.index(end)
    constants = s[i:j]
    s = s[:i]+s[j:]
    helper = '    void update_native_constants(UINT index, const Constants& data) {\n' + '\n'.join(line[4:] for line in constants.splitlines())+'\n    }\n'
    s = replace(s, '    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {', helper+'    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {')
    old = '''        if (!frame.begin(gpu)) throw std::runtime_error("D3D12 frame submitted without a free slot");
        collect_completed();
        auto* list = frame.list.Get();
        auto* back = offscreen ? offscreen->texture.Get() : chain->buffers[index].Get();
        const auto view = offscreen ? offscreen->view() : chain->view(index);
        const auto resting = offscreen ? offscreen->resting_state() : D3D12_RESOURCE_STATE_PRESENT;
        // Capture the resources before recording; even a failed queue signal
        // must not release objects referenced by executed commands.
        leases.hold(index, {pipeline, lut, baker, graph, timing});
        const bool bake = lut && !lut->baked;
        if (bake) baker->record(list, *lut);
        transition(list, back, resting, D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (graph) graph->initialize(list);
        const int slot = timing && phase >= 0 ? timing->start(list) : -1;
        if (graph) {'''
    new = '''        auto* list = frame.list.Get();
        auto* back = offscreen ? offscreen->texture.Get() : chain->buffers[index].Get();
        const bool bake = lut && !lut->baked;
        const bool timed = timing && timing->valid && phase >= 0;
        const bool cacheable = replayEnabled && !graph && pipeline && !bake && (!timed || timing->available(index));
        const ReplayKey key{pipeline.get(), lut.get(), timed ? timing.get() : nullptr, back};
        auto& cache = recorded[index];
        const bool reuse = cacheable && cache.policy.matches(key);
        int slot = reuse && timed ? static_cast<int>(index) : -1;
        if (reuse) {
            // Check before writing the mapped upload memory, not just at submit.
            if (!frame.executable || !replay_ready(gpu.completed(), frame.last, frame.recording, frame.dead))
                throw std::runtime_error("D3D12 replay submitted without a free slot");
            update_native_constants(index, data);
        } else {
            if (!frame.begin(gpu)) throw std::runtime_error("D3D12 frame submitted without a free slot");
            cache = {}; // The old list has now been reset, so its owners can go.
            collect_completed();
            if (cacheable) {
                // Retain before recording/ExecuteCommandLists, even on failure.
                cache.pipeline = pipeline;
                cache.lut = lut;
                if (timed) cache.timing = timing;
            } else {
                leases.hold(index, {pipeline, lut, baker, graph, timing});
            }
            const auto view = offscreen ? offscreen->view() : chain->view(index);
            const auto resting = offscreen ? offscreen->resting_state() : D3D12_RESOURCE_STATE_PRESENT;
            if (!graph) update_native_constants(index, data);
            if (bake) baker->record(list, *lut);
            transition(list, back, resting, D3D12_RESOURCE_STATE_RENDER_TARGET);
            if (graph) graph->initialize(list);
            if (graph && timed) slot = timing->start(list);
            if (graph) {'''
    s = replace(s, old, new)
    old = '''            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->DrawInstanced(3, 1, 0, 0);
        }
        if (timing) timing->end(list, slot);
        transition(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, resting);
        if (offscreen && !offscreen->sampleOnly) offscreen->copy(list);'''
    new = '''            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            // Match the D3D11 single-pass draw interval, not state recording.
            if (timed) slot = cacheable ? timing->start_fixed(list, index) : timing->start(list);
            list->DrawInstanced(3, 1, 0, 0);
            }
            if (timing) timing->end(list, slot);
            transition(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, resting);
            if (offscreen && !offscreen->sampleOnly) offscreen->copy(list);
        }'''
    s = replace(s, old, new)
    # indent graph/native block (now nested in else)
    a=s.index('            if (graph) {\n',s.index('const bool reuse ='))+len('            if (graph) {\n')
    b=s.index('            }\n            if (timing) timing->end',a)
    s=s[:a]+''.join('    '+line if line.strip() else line for line in s[a:b].splitlines(keepends=True))+s[b:]
    s = replace(s, '            last = frame.submit(gpu);', '            last = reuse ? frame.replay(gpu) : frame.submit(gpu);')
    s = replace(s, '        leases.submitted(index, last);', '''        if (cacheable) {
            if (reuse) ++replayHits;
            else {
                cache.policy.recorded(key);
                ++replayRecords;
            }
        } else {
            leases.submitted(index, last);
            if (replayEnabled) ++replayFallbacks;
        }''')
    return s


def build(s):
    if '"d3d12_replay_test"' in s:
        raise ValueError("Replay build already integrated")
    # Reuse an existing validator option, without inventing a new product flag.
    a='''        testProgram(b, target, optimize, .{
            .name = "d3d12_native_layout_test",'''
    s = replace(s, a, '''        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_policy_test",
            .out_name = "d3d12_replay_policy_test.exe",
            .sources = &.{"tests/d3d12_replay_policy_test.cpp"},
        });
        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_test",
            .out_name = "d3d12_replay_test.exe",
            .sources = &.{"tests/d3d12_replay_test.cpp"},
            .extra_libs = &.{"d3d12"},
        });
'''+a)
    a='''        testProgram(b, target, optimize, .{
            .name = "dxc_runtime_test",'''
    return replace(s, a, '''        testProgram(b, target, optimize, .{
            .name = "d3d12_replay_dxc_test",
            .out_name = "d3d12_replay_dxc_test.exe",
            .sources = &.{"tests/d3d12_replay_test.cpp"},
            .flags = &.{"-DSW_DXC_EXPERIMENT"},
            .extra_libs = &.{"d3d12"},
        });
'''+a)


EDITS = {'src/d3d12_device.h':device,'src/d3d12_timing.h':timing,'src/renderer.h':renderer,'src/d3d12_single.h':single,'build.zig':build}


def generate(root):
    parts=[]
    for path,edit in EDITS.items():
        before=(root/path).read_text(encoding='utf-8')
        after=edit(before)
        parts.extend(difflib.unified_diff(before.splitlines(True),after.splitlines(True),fromfile='a/'+path,tofile='b/'+path))
    return ''.join(parts)


if __name__=='__main__':
    try:
        patch=generate(pathlib.Path.cwd())
        sys.stdout.buffer.write(patch.encode('utf-8'))
    except (OSError, ValueError) as e:
        print(f'Replay integration: {e}',file=sys.stderr)
        sys.exit(1)

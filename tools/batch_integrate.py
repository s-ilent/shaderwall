#!/usr/bin/env python3
"""Generate a patch against the current checkout. No in-place edits."""
from pathlib import Path
import difflib
import sys

def one(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'Expected one anchor ({s.count(old)}): {old!r}')
    return s.replace(old, new)

def single(s):
    a = '    void draw(const Constants& data, int phase = -1, double* submit = nullptr, double* present = nullptr) {'
    return one(s, a, '#include "d3d12_batch_replay.inl"\n'+a)

def multi(s):
    a = '#pragma once\n'
    s = one(s,a,a+'#ifdef SW_D3D12_EXPERIMENT\n#include "d3d12_batch_policy.h"\n#endif\n')
    a = '    owners.reserve(swmulti::maxOutputs);'
    s = one(s,a,a+'''
#ifdef SW_D3D12_EXPERIMENT
    wchar_t batchOption[2]{};
    const bool batchEnabled = GetEnvironmentVariableW(L"SHADERWALL_D3D12_BATCH", batchOption, 2) == 1 && batchOption[0] == L'1';
    struct PendingBatch {
        Output* output = nullptr;
        MultiRenderer::BatchItem item;
        Clock::time_point at{};
    };
    std::array<PendingBatch, swmulti::maxOutputs> pendingBatch{};
    uint64_t batchCalls = 0, batchFrames = 0, batchSingletons = 0;
    std::size_t batchMax = 0;
    double batchExecuteUs = 0, batchSignalUs = 0;
#endif''')
    a = '        swparam::PointerCycle pointerCycle;\n        for (auto& p : outputs) {'
    s = one(s,a,'''        swparam::PointerCycle pointerCycle;
        auto finish_draw = [&](Output& p, Clock::time_point at) {
            if (collect) {
                if (p.diagLast != Clock::time_point{}) p.diagInterval.add(std::chrono::duration<double, std::milli>(at - p.diagLast).count());
                p.diagLast = at;
            }
            ++p.frame;
            ++p.intervalPresents;
            ++p.diagnosticPresents;
            ++totalPresents;
            p.due = next_frame(p.due, Clock::now(), p.period);
            if (p.renderer->needs_frame(opts.continuous)) frame_wake(p.due);
        };
#ifdef SW_D3D12_EXPERIMENT
        std::size_t pendingCount = 0;
        auto batch_failed = [&](Output& p, const std::exception& e) {
            const auto reason = p.renderer->dev->GetDeviceRemovedReason();
            bool recoverable = device_lost(reason) || p.renderer->shared->poisoned || SUCCEEDED(reason);
            if (FAILED(reason) && !device_lost(reason)) recoverable = false;
            std::cerr << e.what() << '\\n';
            p.defer(Clock::now());
            if (!p.settings.recovery || !recoverable) p.terminal = true;
        };
        auto submit_single = [&](const PendingBatch& job) {
            auto& p = *job.output;
            try {
                p.renderer->draw(job.item.data, job.item.phase);
                finish_draw(p, job.at);
            } catch (const std::exception& e) { batch_failed(p, e); }
        };
#endif
        for (auto& p : outputs) {''')
    a = '''                p->renderer->draw(data, (p->budget.enabled() && (!p->renderer->cadence.renderOnce || opts.continuous)) || (collect && (!p->renderer->cadence.renderOnce || opts.continuous)) ? 0 : -1);
                if (collect) {
                    if (p->diagLast != Clock::time_point{}) p->diagInterval.add(std::chrono::duration<double, std::milli>(now - p->diagLast).count());
                    p->diagLast = now;
                }
                ++p->frame;
                ++p->intervalPresents;
                ++p->diagnosticPresents;
                ++totalPresents;
                p->due = next_frame(p->due, Clock::now(), p->period);
                if (p->renderer->needs_frame(opts.continuous)) frame_wake(p->due);'''
    s = one(s,a,'''                const int phase = (p->budget.enabled() && (!p->renderer->cadence.renderOnce || opts.continuous)) || (collect && (!p->renderer->cadence.renderOnce || opts.continuous)) ? 0 : -1;
#ifdef SW_D3D12_EXPERIMENT
                // Only already-due, DXGI-reserved and fence-ready native replay
                // hits enter the batch. Never wait or shift a deadline to join.
                if (batchEnabled && pendingCount < pendingBatch.size() && p->renderer->batch_candidate(phase)) {
                    pendingBatch[pendingCount++] = {p.get(), {p->renderer.get(), data, phase}, now};
                    continue;
                }
#endif
                p->renderer->draw(data, phase);
                finish_draw(*p, now);''')
    a = '''        now = Clock::now();
        if (now - report >= std::chrono::seconds(5)) {'''
    s = one(s,a,'''#ifdef SW_D3D12_EXPERIMENT
        // Dispatch in this scheduler sweep, before sleeping or pumping messages.
        // Later output maintenance can cost time; no artificial coalescing window.
        if (pendingCount && WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
            sw12::BatchPlan<swmulti::maxOutputs> plan;
            for (std::size_t i = 0; i < pendingCount; ++i)
                plan.add(pendingBatch[i].item.renderer->shared.get(), pendingBatch[i].output);
            for (std::size_t g = 0; g < plan.count; ++g) {
                const auto& group = plan.groups[g];
                if (group.count == 1) {
                    ++batchSingletons;
                    submit_single(pendingBatch[group.indices[0]]);
                    continue;
                }
                std::array<MultiRenderer::BatchItem, swmulti::maxOutputs> items{};
                bool eligible = true;
                for (std::size_t i = 0; i < group.count; ++i) {
                    items[i] = pendingBatch[group.indices[i]].item;
                    // A different output may have poisoned this shared owner
                    // during the scan. Keep the ordinary recovery path.
                    try { eligible &= items[i].renderer->batch_candidate(items[i].phase); }
                    catch (const std::exception&) { eligible = false; }
                }
                if (!eligible) {
                    for (std::size_t i = 0; i < group.count; ++i) submit_single(pendingBatch[group.indices[i]]);
                    continue;
                }
                try {
                    const auto cost = MultiRenderer::submit_batch(items, group.count);
                    ++batchCalls;
                    batchFrames += group.count;
                    batchMax = std::max(batchMax, group.count);
                    batchExecuteUs += cost.executeUs;
                    batchSignalUs += cost.signalUs;
                } catch (const std::exception& e) {
                    for (std::size_t i = 0; i < group.count; ++i) batch_failed(*pendingBatch[group.indices[i]].output, e);
                    continue;
                }
                // All frame fences and timing metadata are sealed. An individual
                // Present failure must not prevent accounting for other outputs.
                for (std::size_t i = 0; i < group.count; ++i) {
                    const auto& job = pendingBatch[group.indices[i]];
                    auto& p = *job.output;
                    try {
                        p.renderer->present_batch_item();
                        finish_draw(p, job.at);
                    } catch (const std::exception& e) { batch_failed(p, e); }
                }
            }
        }
#endif
'''+a)
    a = '''#ifdef SW_D3D12_EXPERIMENT
    for (auto& p : outputs)
        if (p->renderer && gpu_healthy(*p->renderer->shared)) p->renderer->verify_debug();'''
    return one(s,a,'''#ifdef SW_D3D12_EXPERIMENT
    if (batchEnabled) {
        const double calls = batchCalls ? double(batchCalls) : 1.;
        std::cout << "D3D12 batch: calls=" << batchCalls << " frames=" << batchFrames
                  << " singleton=" << batchSingletons << " max=" << batchMax
                  << " execute_us/call=" << batchExecuteUs / calls << " signal_us/call=" << batchSignalUs / calls << '\\n';
    }
    for (auto& p : outputs)
        if (p->renderer && gpu_healthy(*p->renderer->shared)) p->renderer->verify_debug();''')

def build(s):
    a='        testProgram(b, target, optimize, .{\n            .name = "d3d12_native_layout_test",'
    return one(s,a,'''        testProgram(b, target, optimize, .{
            .name = "d3d12_batch_policy_test",
            .out_name = "d3d12_batch_policy_test.exe",
            .sources = &.{"tests/d3d12_batch_policy_test.cpp"},
        });
'''+a)

def native(s):
    a='        owner->wait(owner->signal());\n        if (debug) {'
    return one(s,a,'''        // Independent outputs sharing the same queue. Offscreen readback makes
        // image comparison deterministic; the production scheduler only batches desktops.
        {
            sw12::SingleRenderer a(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer b(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            sw12::SingleRenderer reference(nullptr, 64, 64, 64, 64, true, swcolor::SurfaceFormat::SDR8, owner, false, {}, true);
            a.replayEnabled = b.replayEnabled = true;
            reference.replayEnabled = false;
            const std::string source = "void mainImage(out float4 c,float2 p){c=float4(iTime,p.x/iResolution.x,0,1);}";
            for (auto* r : {&a, &b, &reference}) r->load_text(source);
            auto read = [](sw12::SingleRenderer& r, uint32_t frame, bool consume = true) {
                r.gpu.wait(r.last);
                std::string pixels;
                expect(r.read_preview(pixels), "Batch readback");
                if (consume) {
                    unsigned samples = 0;
                    r.timing->poll(r.gpu, [&](int phase, uint64_t id, double ms) {
                        expect(phase == 7 && id == frame && ms >= 0, "Batch timestamp identity"); ++samples;
                    }, [](int, uint64_t, unsigned, double) {});
                    expect(samples == 1, "Batch timestamp count");
                }
                return pixels;
            };
            Constants zero{64,64,1,0,0,0,{0,0}};
            for (auto* r : {&a, &b}) { r->draw(zero, 7); read(*r, 0); }
            for (uint32_t frame = 1; frame <= 8; ++frame) {
                Constants x{64,64,1,float(frame)/16,.0625f,frame,{0,0}};
                Constants y{64,64,1,float(frame+4)/16,.0625f,frame,{0,0}};
                std::array<sw12::SingleRenderer::BatchItem,2> items{{{&a,x,7},{&b,y,7}}};
                expect(a.batch_candidate(7) && b.batch_candidate(7), "Batch candidate missing");
                if (frame == 1) {
                    auto invalid = items; invalid[1].renderer = &a;
                    bool rejected = false;
                    try { sw12::SingleRenderer::submit_batch(invalid, 2); } catch (const std::logic_error&) { rejected = true; }
                    expect(rejected && a.replayHits == 0, "Duplicate batch accepted");
                }
                sw12::SingleRenderer::submit_batch(items, 2);
                expect(a.last == b.last && a.last != 0, "Batch fence differs");
                a.present_batch_item(); b.present_batch_item();
                auto pa = read(a, frame, false), pb = read(b, frame, false);
                expect(!a.batch_candidate(7) && !b.batch_candidate(7), "Unconsumed batch timestamp reused");
                for (auto* r : {&a, &b}) {
                    unsigned n = 0;
                    r->timing->poll(r->gpu, [&](int phase,uint64_t id,double ms) {expect(phase == 7 && id == frame && ms >= 0, "Batch timing"); ++n;}, [](int,uint64_t,unsigned,double) {});
                    expect(n == 1, "Batch timing missing");
                }
                reference.draw(x, 7); expect(read(reference, frame) == pa, "Batch A image differs");
                reference.draw(y, 7); expect(read(reference, frame) == pb, "Batch B image differs");
            }
            expect(a.replayHits == 8 && b.replayHits == 8 && a.replayRecords == 1 && b.replayRecords == 1, "Batch replay counters");
            std::cout << "PASS: 8 two-output batches, 16 images and timing samples\\n";
        }
'''+a)

TRANSFORMS={'src/d3d12_single.h':single,'src/multi_controller.h':multi,'build.zig':build,'tests/d3d12_replay_test.cpp':native}
def main():
    patches=[]
    for path, transform in TRANSFORMS.items():
        old=Path(path).read_text(encoding='utf-8')
        new=transform(old)
        patches.extend(difflib.unified_diff(old.splitlines(True),new.splitlines(True),'a/'+path,'b/'+path))
    sys.stdout.write(''.join(patches))
if __name__=='__main__': main()

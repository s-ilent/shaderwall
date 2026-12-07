# Direct command list replay: optimization experiment 1

Baseline inspected: `renderer/d3d12` at `f055a8657abf3544728e9e95f5a5e4945484957b`.
This is an opt-in performance experiment; no default, package or profile changes.

## Integrate

Apply the new-files patch, then run the checked generator from the repository root:

```bat
git apply --check PATH\shaderwall-d3d12-replay.patch
git apply PATH\shaderwall-d3d12-replay.patch
python tools\replay_integrate.py > build\replay-integration.patch
git apply --check build\replay-integration.patch
git apply build\replay-integration.patch
python tests\test_replay_integrate.py
```

The generator edits `d3d12_device.h`, `d3d12_timing.h`, `renderer.h`,
`d3d12_single.h` and `build.zig`. It emits only after every exact anchor succeeds.
If Codex's tree has advanced or been reformatted, reconcile semantically. Use the
existing branch's native fixes; never replace entire headers from old snapshots.

## Contract

`SHADERWALL_D3D12_REPLAY=1` enables native single-pass direct-list replay per
renderer (both DXBC and DXIL). Unset or `0` selects normal recording. No new
allocator, command queue, descriptor heap, root signature, or per-frame allocation.

Each existing Frame keeps its allocator and closed list. A cache per frame slot
owns the exact PSO, LUT/descriptor heap and (if used) query resources that the
list references. The key is the pipeline, LUT, timing object and render target
identity. The slot index fixes its upload address, RTV and query indices.
A resource is not released from this cache until the previous execution has
completed and the list has been reset. The active renderer owns the target,
upload and shared roots. Swapchain replacement drains after Present, then
resets cached lists before the old swapchain can be released. No per-frame wait
is introduced. Cached objects can stay alive during pause until replacement,
slot reuse or destruction; bounded by the existing slot count.

On a hit: check slot/fence, write constants, execute the existing closed list,
signal, present. No allocator/list reset, state recording, or list close. The
existing shader ABI, pacing, static latch, resource transitions, output-local
constants and presentation call remain. Fence checks are intentionally retained.
The opt-in path still writes the same constants as the reference, not dirty-only
uploads, so this experiment isolates CPU command recording costs.

First-time LUT bake and graph workloads use the normal recorder. A baked LUT
can be replayed. Offscreen readback copies are part of the recorded list;
existing `unread` and completion gates continue to apply. Sample-only previews
return to shader-resource state. Any root-signature/PSO binding change implies a
new PSO identity. A surface change explicitly discards all recorded variants.
Parameter, exposure and cursor edits change data, not GPU addresses.

The graph path is deliberately unchanged (including feedback semantics). A
future experiment can specialize lists for backbuffer × feedback parity, once
the single-pass results justify it. Do not implement this now.

## Timing

Single-pass GPU draw timestamps bracket `Draw`/`DrawInstanced` on both backends.
Previously DX12 started before state binding and DX11 ended after unbinding.
This changes the metric boundary for *both* old and replay paths; historical
GPU draw values are not directly comparable to new ones. Multipass timing
boundaries unchanged.

A replay list can be untimed or timed with fixed query pair for its slot. Timing
mode/ring changes invalidate the recorded variant lazily. The existing Timing
ring owns sample identity and tracks pending fences. If a fixed query slot is
occupied (even when completed but unconsumed), use the normal recorder and
another available query slot. Never overwrite a pending sample. If the ring
is full, the existing skipped counter applies. No silent loss of samples.
On normal low-rate workloads, the controller should consume the query before
reuse. Log record/hit/fallback counts at renderer teardown, including warmup.
Counts are diagnostic, not benchmark metrics. An instrumented phase transition
may require one re-record per backbuffer.

## Native validation required

Build with `-Dd3d12-experiment=true -Ddxc-experiment=true` and the existing
consumer options. Run `verify --quick`, then:

```bat
build\validation\d3d12_replay_policy_test.exe
build\validation\d3d12_replay_test.exe --gpu-validation
build\validation\d3d12_replay_test.exe --hardware --gpu-validation
build\validation\d3d12_replay_dxc_test.exe --gpu-validation
build\validation\d3d12_replay_dxc_test.exe --hardware --gpu-validation
```

The native tests compare complete 64×64 RGBA8 frames against the ordinary
recorder on the same device and PSO, changing time, parameters and exposure.
They check exact replay counts, instrumented/untimed transitions, unconsumed
query fallback, shader compile rollback, initial LUT bake then baked-LUT replay,
graph fallback, static cadence and warning/error-free teardown. These tests are
written but not run in the Linux authoring environment. If native compilation
fails, fix the issue and retain the strong validation assertions.

Run existing preview, native editor, graph, foundation and screensaver tests
with replay off and on, with WARP/hardware and debug/GBV as appropriate.
Also run visible single- and multi-output desktop tests, resize/scale changes,
HDR switching, LUT replacement, parameter/exposure/cursor updates, reload and
invalid reload, pause/resume, independent monitor pacing, recovery and shutdown.
Check both swapchain slots actually replay, not merely an offscreen slot.
Verify warning-free teardown including resize with stale recorded resources.
For failure paths retain the existing fail-closed device/queue policy; never
retry a possibly executed list after a failed signal. Do not terminate unrelated
processes or change registration. Finish with `verify --full`.

## Performance experiment

First reproduce the existing A/B/C benchmark with the corrected timing scopes
and replay disabled, with debug/GBV disabled and idle GPU environment. Use the
same executable hashes, source, adapter, dimensions and transport for replay
comparisons. Record the replay setting in the run note and output directory.
For example (Command Prompt):

```bat
set SHADERWALL_D3D12_REPLAY=0
python tools\compare_backends.py run --profile smoke --backends ABC --rounds 3 --phase-seconds 20 --warmup 5 --out build\replay-off --execute
set SHADERWALL_D3D12_REPLAY=1
python tools\compare_backends.py run --profile smoke --backends ABC --rounds 3 --phase-seconds 20 --warmup 5 --out build\replay-on --execute
set SHADERWALL_D3D12_REPLAY=
```

Prefer counterbalanced off/on blocks if comparing small changes. Check output
logs for replay hit count and zero unexpected fallbacks. Compare B-off vs B-on
and C-off vs C-on before A vs B/C. Record actual CPU usage (not just API wall
clock), GPU draw, present call, WS/private commit, VRAM, power and cadence.
Report instrumented and noninstrumented steady-state costs separately. Use
identical bytecode and report identity; do not assume API-only comparability.
No performance improvement is claimed from the portable tests. If CPU submission
is still dominated by ExecuteCommandLists/Signal, profile those calls before
changing synchronization. If GPU draw remains slower, inspect GPU clocks and
hardware shader machine code; replay doesn't remove GPU-side state execution.

Next candidates (separate measured experiments): dirty-only constants,
Root Signature 1.1 static-while-set-at-execute, smaller root signatures, graph
replay. Do not add bundles, general RHI, or new queues without evidence.

## Authoring evidence

Portable policy test: 262,144 fence/recording/dead combinations plus key
invalidation and device removal; Clang C++17 warnings-as-errors, ASan/UBSan.
Python generator tests: three tests; anchor matching, timing guard, atomic
patch generation without modification. Generated application tested on focused
snippets copied from the inspected headers, not a complete checkout. Windows
SDK/toolchain and direct Git network access are unavailable here. No remote
commit or native result claimed.

## Native validation record (integrated)

Integrated at `9e6addf` on `renderer/d3d12`, after phases 1 to 9 and the
bytecode identity work. Opt-in through `SHADERWALL_D3D12_REPLAY=1`, off by
default, production backend unchanged.

The generator was authored against `f055a86` and performs the single-pass
timestamp alignment itself. That supersedes the alignment committed at
`8fda6bf`, so `d3d12_device.h` and `d3d12_single.h` were restored to the
authoring baseline before generating rather than hand-merging a rewrite of the
draw path. The submission profiler from `013a869` was then re-applied and
extended to report recording and hit frames separately.

Ran on WARP and on the RTX 3090 Ti with the debug layer and GPU-based validation:

| Gate | Result |
| --- | --- |
| d3d12_replay_policy_test | PASS, 262144 readiness cases |
| d3d12_replay_test, WARP and hardware | PASS, byte parity, dynamic constants, timing fallback, rollback, HDR LUT, static cadence, 36 consumed timestamps |
| d3d12_replay_dxc_test, WARP and hardware | PASS, same assertions for signed DXIL |

Every earlier validator passes with replay off and on.

### Measured cost of a replayed list

The predicted saving assumed `ExecuteCommandLists` costs the same on a
previously submitted list. It does not. Preview at 20 FPS, 160 frames, CPU under
external load so the figures are indicative only:

| path | frames | execute us | signal us | begin/record/close us |
| --- | --- | --- | --- | --- |
| record | 160 | 107.06 | 7.40 | 52.80 / 33.80 / 17.18 |
| replay | 158 | 129.13 | 14.40 | not paid |

`ExecuteCommandLists` is about 21% slower on a replayed list and the fence
signal about twice the cost, so the gain comes from skipping reset, record and
close. Per hit the total falls from about 218 us to about 143 us, roughly a
third rather than the 41 to 43% predicted. Acceptance waits on a measurement
with an idle GPU.

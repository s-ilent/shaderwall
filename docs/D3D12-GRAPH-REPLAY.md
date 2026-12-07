# D3D12 graph replay experiment

Authoring baseline `b56b2b6821e25b15f7b5bafb40fcd7339adc1155` on
`renderer/d3d12`. Apply after the replay, Root Signature 1.1 and specialized
root experiments. Compatible with retaining or removing dirty uploads: the
constant writers are not changed. No production defaults change.

## Design

The single-pass replay experiment established one reusable direct list per
frame/backbuffer slot. Extend the same slots to graphs, rather than allocate
four new list/allocator pairs before measuring their value. The cache key now
includes graph identity and feedback parity in addition to the existing
pipeline, LUT, query object and output resource identities. No-history graphs
canonicalize parity to zero. A history graph on alternating backbuffers can
record a stable list for each slot. A mismatch (including a one-slot feedback
preview, or nonalternating DXGI indices) re-records the existing slot. This
is a safe bounded cache, not a promise that all presentation schedules hit.

On the first graph frame, record/submit all initialization and uploads normally;
never put the first initialization or LUT bake into a reusable command stream.
Queued initialization is sufficient for later draws on the same direct queue.
Every recurring pass returns its render target and generated mips to PSR; the
output returns to its previous resting state (PRESENT, COPY_SOURCE, or PSR).

On a hit, check the existing slot fence before writing constants. Reuse the
same graph traversal to calculate normalized graph time, per-pass extents,
channel resolution and channel times, parameter bytes and cursor conversion.
Update CPU-side destination times in pass order even without command recording:
a later pass must observe the current time of an earlier producer and the
previous time of a self/later producer. Do not copy or rewrite descriptors,
record barriers, bind PSOs, generate mips on the CPU, or record a draw. The
GPU executes all of those recorded commands, including mip rendering and
feedback transitions, again. Graph descriptor ranges are already per slot;
only the owning slot's ordinary recorder may rewrite them after its fence.
Root Signature 1.1 graph SRV ranges must remain volatile; the sampler table
remains immutable. No reflection or source rewriting on replay hits.

Cached lists retain the graph, LUT and timing objects through reset. The graph
owns its descriptor heaps, upload resource, assets, buffers and PSOs. The
existing reconfiguration drain/discard must remain before image PSO replacement
or surface swap. Shader load failure does not invalidate the active graph.
No changes to graph execution order, ABI, pacing, feedback, lifetime, or
constant writer selection. Do not remove the existing non-cacheable frame
leases or device-poison handling.

Instrumented lists use fixed query slots. On a hit restore the pass mask before
submission: poll clears the CPU metadata, but recorded ResolveQueryData still
contains all the pass queries. If a query remains unconsumed, record through
the existing timing ring rather than overwrite a pending result. Keep frame
and phase identities unchanged. Graph aggregate timing boundaries are unchanged.

## Integration

From the Windows worktree, in cmd.exe (not PowerShell redirection):

```
git apply --check PATH\shaderwall-d3d12-graph-replay.patch
git apply PATH\shaderwall-d3d12-graph-replay.patch
python tools\graph_replay_integrate.py > build\graph-replay-integration.patch
git apply --check build\graph-replay-integration.patch
git apply build\graph-replay-integration.patch
python tests\test_graph_replay_integrate.py
```

The generator checks exact unique source anchors; reconcile semantically if
Codex's subsequent changes have moved any. Do not overwrite native fixes or
restore old files. Run the existing formatting and full regression gates.

`SHADERWALL_D3D12_GRAPH_REPLAY=1` enables graph replay independently of
`SHADERWALL_D3D12_REPLAY`. Off by default. Teardown reports
`D3D12 graph replay: recorded=N reused=N fallback=N`. Records include
parity/key changes; fallback includes first initialization, bake, or occupied
fixed query. Existing CPU profile records and hits cover both types. Compare
like-for-like graph workloads in separate processes to interpret those totals.

## Native acceptance

Build the existing D3D12 experiment and DXC experiment with the usual Zig
commands. The new portable validator is `d3d12_graph_replay_policy_test.exe`.
The existing graph and replay tests have been extended:

- `d3d12_graph_test.exe --graph-replay --gpu-validation` and repeat with
  `--hardware`. The existing three-way D3D11/expected/D3D12 FP32 oracle
  compares all 1536 components over six frames, including feedback, mips and
  channel times. With alternating slots it must record initialization once,
  record the two reusable variants, and hit three times. Require all 18 pass
  timings and six aggregate samples, with no rejections or warning/error.
- Repeat the graph test without `--graph-replay` for the reference path.
- Existing `d3d12_replay_test.exe` and `d3d12_replay_dxc_test.exe` with
  `--gpu-validation`, then `--hardware --gpu-validation`. Their new graph
  cases compare complete offscreen images with and without graph replay for
  both bytecode paths. Require six hits for eight no-history frames; require
  no further hits when a self-feedback graph alternates parity on one slot.
- Repeat with Root Signature 1.1 on/off and dirty uploads on/off if retained.
  Verify the warning gate, including after GPU drain and destruction of the
  graph/list resources (the existing graph test checks its queue before local
  destruction; additionally capture the teardown queue in native acceptance).
- Desktop: continuous feedback and five-pass graph, both backbuffers, no
  pending samples overwritten; compare actual rendered output and timestamps.
  Force nonalternating slots or a failed Present/occlusion if supported by the
  test harness; require mismatch to re-record, not reuse wrong descriptors.
  Test live parameters, cursor, exposure, HDR LUT replacement, resize,
  graph->native->graph, invalid reload, suspend/resume, adapter recovery,
  simultaneous independent graphs. No additional GPU resources per variant.
- Explicitly force a graph timing fallback by leaving a fixed slot's sample
  unconsumed. Confirm both sample identities and all per-pass values survive.
  Test graph LUT baking and LUT replacement with queued earlier frames.
  These desktop/fault tests are not claimed by the portable policy checks.

## Measurement and retention

Use identical binaries, bytecode, surface and settings; compare graph replay
0/1 with counters, then use the existing phase-8 harness on an idle GPU with
instrumentation disabled as appropriate. Representative workloads: no-history
multipass, self/later feedback graph with mipmapped channels, five-pass graph,
HDR graph. Report cache hit counts by renderer and actual present rates; record
submission stage profile, draw/pass times, CPU usage, memory and bracketed
board power. Do not infer a power gain from fewer CPU commands. Replay does
not eliminate GPU draws or mip generation. Do not increase cache size just to
make an offscreen one-slot feedback microbenchmark look better; determine if
real desktop hit rate warrants four variants first.

## Portable validation in authoring environment

131,099 policy assertions with Clang C++17 `-Wall -Wextra -Werror -pedantic`
ASan/UBSan, three generator fixture tests. All 31 integration anchors checked
against the pinned remote files. Generator tests construct focused literal
anchor fixtures; no full Windows checkout or GPU is available here. Native
compilation, visual checks and actual performance are outstanding. Do not
promote based on this document or the portable counts alone.

## Measurement record (indicative only)

culture.swg in preview at 20 FPS, replay off against on, medians of two rounds.
Replay off costs about 182 us of submission per frame. Replay on records three
frames, reuses 157 and falls back once, at about 92.5 us per hit, a reduction of
roughly 49 percent. That matches the single-pass result and confirms the
mechanism carries to the multipass path without changing feedback behaviour.

Counter balance, per-call cost and desktop hit rate on two outputs still need the
idle-GPU wallpaper run.

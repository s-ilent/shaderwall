# D3D12 stage 4: multipass graphs

Apply after stages 1–3 on `renderer/d3d12`. The source baseline is
`c77f62f422cdf20c30f75085a0572068b4fbb3df`. The remote branch was not visible
when this patch was produced. Reconcile any Codex native fixes before applying.
The implementation is experimental; no native Windows compiler or GPU execution
was available in the authoring environment. Do not merge to main.

## Implementation

- Native SWG source uses `shader_source::prepare()` and the existing SWP7/8
  graph package. The existing reflection (`swgraph::inspect`) validates the
  SM5 register and metadata contracts. No new file format or source dialect.
- `Graph12` uses `swp::plan`, `swp::extent`, `swp::read_index`, and the same
  graph-local animation time/feedback frame numbering as D3D11. History is
  double-buffered only where the topology requires it. All levels of feedback
  targets start at zero. Frame state advances after successful queue submission.
- Constant upload is 15,360 logical bytes per graph: six 256-byte blocks for
  each of five pass IDs and two fence-protected frame slots. Registers b0/b1/b2/
  b3/b4/b7 preserve the frame/date/channel/parameter/cursor/display ABI.
- Descriptor tables t3–t6 and t8–t9 share one per-graph shader-visible SRV heap
  with per-slot/pass ranges. s3–s6 are immutable sampler descriptors, s8/s9
  static LUT samplers. CPU-only SRVs supply channel copies; LUT SRVs are created
  directly in the graph heap, never copied from a shader-visible heap.
- A texture-only graphics downsampler uses one-mip, one-array-slice SRVs and
  one-subresource RTVs with explicit PSR→RT→PSR barriers. sRGB SRVs decode and
  sRGB RTVs encode. Cubes generate mips per face and are subsequently sampled
  as cubes. D3D11 GenerateMips exact numerical parity is NOT assumed, notably
  for NPOT and cube seams. All 11 buffer format mappings use the existing
  `swgraph::dxgi_format`; runtime support is checked.
- WIC decodes assets using the existing flag/face semantics. Upload footprints
  come from GetCopyableFootprints, with 512-byte placement and padded row pitch.
  Initial copy/clear/mip work records on first draw, before frame timing. Staging
  buffers retire at the initialization fence. No background copy/compute queue.
- Graph reload allocates and reflects a candidate before publishing, and the
  existing frame leases retain the old graph (including all descriptors,
  upload, PSOs and textures). The initial upload budget is not the same as the
  512 MiB logical default-heap texture budget. Actual allocation alignment,
  upload staging and simultaneous old/new graphs increase peak GPU memory.
- Presentation changes rebuild only the Image PSO and preserve feedback state.
  The existing surface replacement queue drain remains for safe presentation
  and PSO mutation. Pipeline and asset sharing across outputs is deferred.
- Timing ring has 12 queries per sample (total plus five pass pairs). Resolve
  only the recorded pairs, preserving slot masks until consumed. Total includes
  feedback mip generation, per-pass draws exclude mip generation; first asset
  initialization and LUT bake are excluded. Compare scope against D3D11 in
  benchmark interpretation. No timestamp resource replacement on shader reload.

## Tests executed in authoring environment

`g++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-pie -no-pie`:
- graph layout: PASS, 30,809 assertions; aligned/disjoint CBVs, zero fill,
  mip counts/subresources, logical budget and rejection.
- stage 1 shader container, stage 2 native layout, stage 3 frame leases: PASS.
These tests do not compile or execute D3D12 or prove visual equivalence.

## Native Codex validation

```bat
zig build -Dtarget=x86_64-windows-gnu -Dd3d12-probe=true -Dd3d12-experiment=true --prefix build
build\validation\d3d12_graph_layout_test.exe
build\validation\d3d12_graph_test.exe --debug
build\validation\d3d12_graph_test.exe --hardware --debug
```

The new native validator uses identical DXBC in both backends. It compares
six 8×8 RGBA32F frames (1,536 components) against exact expected values and
D3D11 readback: A reads self and later B's prior frame, B reads current A,
Image samples A mip 2 and current B and checks channel time and local frame.
It requires six total and eighteen per-pass valid timestamp samples. WARP
and hardware runs are independent. Use GPU-based validation if available.

Additional required coverage BEFORE declaring graph parity:

1. Run all original package/graph/static/parameter/exposure/HDR validators
   and previous D3D12 validators. Record exact commands, adapter and results.
2. Exercise every buffer format, fixed/scaled and NPOT dimensions, absent
   channels, all sampler filter/wrap combinations and subresource levels.
3. Upload nonuniform RGBA and sRGB images, with/without Y flip; compare base
   level and mips. Use a six-colour cube and asymmetric face patterns to check
   face order/orientation, mip selection and edge filtering. Compare D3D11
   GenerateMips and characterize any differences rather than silently accepting.
4. Validate native parameter/cursor remapping per pass, graph date/channel
   metadata, exposure and authored HDR LUT domains on SDR/scRGB/PQ. Compare
   exact DXBC, do not conflate compiler changes with API migration.
5. Launch actual bundled SWG graphs in experimental desktop and preview
   modes. Exercise static latch, pause/unpause, failed shader reload rollback,
   graph↔single-pass switching during outstanding work, output colour mode
   changes without feedback reset, recovery, memory bounds and device removal.
6. Verify D3D12 debug queue is clean, including GPU-based validation and
   resource lifetime teardown. Review 3D LUT, mip RTV/SRV and descriptor
   heap rebinding on the Image pass. Measure live resident/peak GPU memory.
7. Run `verify.cmd --quick` before each commit and full verification before
   a substantive completion. No main merge or production default changes.

## Remaining work

Native compilation, graphical equivalence, additional asset/mip validators,
per-adapter PSO/asset sharing, and cross-monitor integration. Current graph
execution is single-output, and runtime FXC/DXBC remains the compiler baseline.
DXC packaging, SM6 reflection, DXIL graph execution, editor/screensaver
integration and comparative performance gates are still future stages.

# Experimental D3D12 migration

Baseline: c77f62f422cdf20c30f75085a0572068b4fbb3df. No production default change.
This patch is prepared outside Windows; native compilation and execution are pending.
`verify --quick` is mandatory before committing, and `verify --full` before calling a substantive slice complete. No remote branch was created (GitHub 403).

## Source audit and boundaries

- `renderer.h`: SharedGpu, Renderer, SurfaceCandidate, prepare_surface/reconfigure, native/graph load, render/draw. Replace API objects and draw; preserve prepare/publish/rollback semantics, static latch, shader selection and public operations. All back buffers must be tracked separately by current index. Retire old resources by fence.
- `render_graph.h`: reflection, WIC decode, format mapping, ImmutableGpu, surfaces/buffers/assets, Graph draw. Preserve decode, package validation, pass ordering, budget, asset keys and `swp::plan`. Port per-pass resource state, feedback and mipmaps. D3D12 has no GenerateMips: use per-level graphics downsample on filterable renderable formats initially, validate cube seams and sRGB sampling. Do not lose mip support silently.
- `color_lut_win.h`: port 3D FP16 UAV bake to compute on direct queue, UAV/order transitions, SRV and cache lifetime. Retain `gt7_shader.h`, `display_color.h`, `lut_cache_key.h`, wrapper and exposure math.
- `gpu_timing.h`: replace disjoint/timestamp queries with timestamp heap + per-slot readback, resolve and publish after fence; use direct queue frequency. Retain metrics/diagnostic aggregation and policy. Don't synchronously wait for timing.
- `native_inputs.h`: keep CPU parameter packing, validation and cursor normalization; put immutable per-draw constants in upload slice or root constants. `shader_source.h`, `static_reflection.h`, `graph_input_reflection.h`, `exposure_reflection.h`: separate backend-neutral reflection facts from D3D11 reflection objects. Preserve strict register, buffer size, member layout and static classification contracts.
- `graph_compile.h`, `native_shader.h`: retain source composition; make compiler target/cache namespace explicit. `package.h`, `package_metadata.h`, `graph_source.h`, `shader_parameters.h`: retain wire model and CPU planning. `immutable_cache.h`: retain weak-cache pattern but hold strong references through fence retirement.
- `multi_controller.h`: GpuPool keyed by adapter LUID, Output state, frame reservation and recovery. Retain policy; replace device health, readiness, timing and renderer-facing operations. `main.cpp` single-output path and `saver.cpp` adapter pool/output need same migration. Keep host window, tray, screensaver mutex and recovery policy.
- `hdr_output.h` retains DXGI format/colour-space checks, DisplayConfig and monitor probing. DComp uses CreateSwapChainForComposition(queue), DCompositionCreateDevice2(nullptr, IDCompositionDevice) for visual-only trees; preserve FLIP_SEQUENTIAL, stretch, two buffers, latency 1 and PQ fallback. Keep requested vs actual format and update b7 to actual encoding. SDR8, SDR10, relative FP16 SDR, absolute scRGB, PQ all matter.
- `embedded_preview.h`, `settings_editor.cpp`, `gallery_imgui.h`, `library_win.h`: D3D11 SRVs, completion queries, WIC thumbnail readback/upload and ImGui DX11. Retain editor initially; for DXIL-only previews, prefer an independent D3D12 offscreen render + bounded asynchronous CPU readback/upload at preview size, measure before pursuing shared handles. Eventually use upstream ImGui DX12 if useful; preserve UI code.
- `build.zig`, `zig-shim.h`, `tools/compile_shader.py`, `tools/pack_wallpaper.py`, `tools/corpus_check.py`, `tools/release_gate.py`, `tools/stage.py`, `tools/release_pack.py`, `tools/verify.py`: build, ABI fixtures, compiler dispatch and packaging. Review current validator scripts rather than trusting stale counts in docs. No SDK or Visual Studio requirement for shipping/build; MSVC and clang-tidy remain verification tools.
- CPU-side pacing/static/performance/resolution/occlusion/workload/recovery, settings/TOML, diagnostics transport, WIC decode and PNG encode remain reusable. No general-purpose RHI.

## Submission and lifetime

One direct queue per adapter, two frame slots per output initially; each has a completion fence and transient descriptor/upload slices. Don't reset allocator, overwrite GPU-visible descriptors/constants or destroy resources until completion. Reserve DXGI readiness independently from GPU slot readiness, preserve a reservation until consumed, skip missed deadlines. No global drain in steady-state rendering. Fence signals after submission protect allocator/resources; swapchain replacement additionally accounts for presentation and compositor ownership. Stage new shader/PSOs/resources/swapchain, publish one DComp transaction, retain old on failure. Handle device removal separately, abandon invalid device timeline and recreate per-adapter resources; do not wait indefinitely on removed device. Use finite/cancellable recovery waits in production; initial probe waits only for controlled readback. Shared immutable resources and PSOs keyed by exact shader identity + root/format. Start committed resources, measure allocation sizes/budgets before suballocation/D3D12MA. Descriptor tables for t3..6/s3..6, t8/9/s8/9, CBVs b0..4/b7 as reflected; reserve null descriptors of correct dimension and distinct per-pass data. Upload slices aligned to 256 bytes for CBVs, texture footprints through GetCopyableFootprints. No speculative compute/copy queues.

## Compiler and package policy

SM5 DXBC baseline on D3D12 first. Both DXBC and DXIL have outer DXBC magic: classify SHDR/SHEX vs DXIL chunks, then reflect and validate the program. New classifier is not a security validator and is not yet wired into package parsing. Preserve old SWP7/8 DXBC acceptance; do not let DXIL accidentally reach D3D11; don't change wire format until an explicit artifact-kind contract and downgrade behaviour are agreed. Keep source/metadata separate from bytecode. Cache identity includes backend/container kind, compiler+validator identity, entry/profile, wrapper/schema version, language/optimization/matrix flags, defines and include content. DXIL reflection via IDxcUtils::CreateReflection with compiler DXC_OUT_REFLECTION or IDxcContainerReflection on imported containers; normalize facts for existing ABI checks. Pin matched official x64 dxcompiler.dll and dxil.dll plus dxc.exe for offline tools, hash and licenses/notices; use app-relative safe DLL loading, no PATH dependency for runtime. Retain FXC baseline and current GLSL translation path during comparisons. SM6.0 initially, explicit HLSL language version and default column-major packing, strict/opt3 parity. Audit implicit splats/conversions, macro expansion, legacy intrinsics, loop attributes, matrix layout, NaN/precision and register packing; use compatibility flags only where demonstrated. Native 16-bit requires SM6.2 plus Native16BitShaderOpsSupported and opt-in; wave support separately checked. Do not change default shader precision.

Minimum: Windows 10/11 x64, D3D12 driver/feature level 11_0 for probe; SM6.0 query for DXIL mode. Existing Win10 support unvalidated. No Agility SDK initially. D3D11-only hardware may lose support if D3D12 becomes exclusive; no permanent decision before measurements. WARP is test mode only.

## Staged gates

0. Current patch: portable container classifier and opt-in native probe. Existing wrapper and vertex shader, DXBC compiled in-process, optional equivalent externally compiled DXIL; offscreen exact SDR/scRGB pixels, GPU timestamp resolve, hardware-only SDR/FP16/PQ composition swapchain creation. No desktop presentation or production backend integration yet. Tests are designed but native runs pending. Composition helper is initial code, not used by current validator.
1. Native build, debug layer/WARP, equivalent DXBC and DXIL, corpus shader compilation and reflection. Add hardware hidden-window composition attach/commit/present, two swapchain buffers, resize/recreate, bounded frame slots, existing pacing and failure recovery. Add packed PQ readback and SDR10/relative FP16 tests. Gate: exact fixtures and no debug errors; no desktop changes.
2. Integrate experimental renderer selection into controller (single/multi/saver shared path). Preserve default D3D11. Native shader parameters, static latch, exposure, live switching, all surface encodings and timing. Gate: existing single/multi/pacing/HDR gates, native mixed monitor supervised validation.
3. Port graph executor, feedback ping-pong, textures/cubes/mip generation and LUT. Gate: graph ABI, graph-inputs, culture, catalogue, colour-contract and HDR validators, deterministic sequences and repeated reload, verify no per-output feedback sharing. Compare image errors to D3D11 at fixed times/frame/date/cursor/parameters; exact where expected, justified FP16/PQ tolerance otherwise.
4. DXC runtime/API, pin package and deployment, reflection and corpus parity; opt-in DXIL native and graph compilation. Offline tools share flags, cache version; negative tests for unavailable DLLs, bad or wrong-backend cache, malformed payloads. Keep compatible DXBC and preserve saved assignments. Gate: clean staged system without SDK/FXC for DXC, import tooling separately documented.
5. Benchmark: D3D11 DXBC, D3D12 same DXBC, D3D12 equivalent DXIL, D3D12 opt-in SM6 optimization. Same adapter/output/format/scale/fps/shader/time and parameters. Static, Aurora, Horizon, feedback, multi, paused/covered, switch and long suspension. Alternate run order, warm-up, several repetitions, capture idle baseline/DWM/driver/clocks/temp. Record GPU draw and submit/present timing, cadence p50/p95/p99 and misses, CPU time, WS/private commit, DXGI local/nonlocal process usage, resource allocations, adapter-wide power and background load. Measure cold/warm compilation, dependency sizes and recovery. WARP correctness only. Native RTX3090Ti hardware and physical HDR review separate. Existing gates must not regress. Do not select winner until actual measurements.
6. Editor/saver/thumbnail parity, live params, library/cycling/recovery and packaging. Keep D3D11 editor until DXIL preview route works. Final recommendation based on measured resource and compatibility tradeoffs. No merge without approval.

## Native execution (pending)

Apply the patch in a dedicated worktree. Run `verify.cmd --quick` before commit, `verify.cmd --full` before claiming completion. Build the optional programs with `zig build -Dtarget=x86_64-windows-gnu -Dd3d12-probe=true --prefix build` (use same flags as build.cmd for normal build). Run:

```
build\validation\shader_container_test.exe
build\validation\d3d12_probe.exe --debug
build\validation\d3d12_probe.exe --hardware --debug --composition
build\validation\d3d12_probe.exe --emit-source build\probe
```

With the pinned official DXC distribution available to developer:

```
dxc -E main -T vs_6_0 -HV 2018 -O3 -Ges -Fo build\probe.vs.dxil build\probe.vs.hlsl
dxc -E main -T ps_6_0 -HV 2018 -O3 -Ges -Fo build\probe.ps.dxil build\probe.ps.hlsl
build\validation\d3d12_probe.exe --debug --vs build\probe.vs.dxil --ps build\probe.ps.dxil
```

Explicit debug layer required if requested; missing Graphics Tools must not count as pass. Probe outputs timestamps for plumbing only, not a benchmark. DXC is not yet vendored, pinned or loaded by runtime. Native source has not been compiled in this environment. Portable classifier tests passed on Linux with g++ C++17, warnings-as-errors, ASan/UBSan using synthetic containers; real DXBC/DXIL fixtures remain pending.

## Stage 0 native validation record

Recorded on this machine (Windows, Zig 0.17.1, MinGW target) after integrating the
patch. The sections above remain the design; this records what actually ran, and
supersedes the "pending" statements where they now disagree.

Build (the optional targets are separate from the default product):

    zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true -Dd3d12-probe=true

The build tree must have free space and `zig` on PATH: build.zig shells out to
`zig rc` for the .rc resources. Zig 0.17.1 accepts `--cache-dir` but not
`--global-cache-dir` on `zig build`; use the `ZIG_GLOBAL_CACHE_DIR` environment
variable to relocate the global cache.

Results:

| Check | WARP | RTX 3090 Ti |
| --- | --- | --- |
| shader_container_test | PASS | PASS |
| probe SDR8 (B8G8R8A8_UNORM), encoding 0 | PASS exact | PASS exact |
| probe relative-linear SDR16, encoding 1 | PASS 1.0 | PASS 1.0 |
| probe absolute scRGB16, encoding 2 | PASS 2.0 | PASS 2.0 |
| DXBC (fxc 10.1, vs_5_0/ps_5_0) | PASS | PASS |
| DXIL signed (dxc 1.9.0.5512, SM 6.0) | PASS | PASS |
| DXIL unsigned (-Vd) | rejected | rejected |
| composition swapchain, 5 formats | skipped | constructed |
| GPU-based validation | unavailable | unavailable |
| debug layer | unavailable | unavailable |

GPU timestamp frequency is 10 MHz on WARP and 1 GHz on the 3090 Ti (1 ns/tick);
WARP's value is QPC-derived and carries no GPU-clock meaning. The timestamps are
plumbing evidence only, not a benchmark. Actual swapchain formats: SDR8 ->
B8G8R8A8_UNORM, SDR10 and PQ10 -> R10G10B10A2_UNORM, LinearSDR16 and ScRGB16 ->
R16G16B16A16_FLOAT, all with two FLIP_SEQUENTIAL buffers and frame latency 1. PQ
was accepted on this hardware, so the PQ->ScRGB16 fallback path was not
exercised; it remains covered by inspection only.

Unsigned DXIL fails CreateGraphicsPipelineState with E_INVALIDARG (0x80070057) on
both WARP and hardware, so a signing story is a prerequisite for any runtime DXC
work. The debug layer and GPU-based validation are unavailable because the
Windows "Graphics Tools" optional feature is absent; installing it needs
elevation:

    DISM /Online /Add-Capability /CapabilityName:Tools.Graphics.DirectX~~~~0.0.1.0

Deviations from the supplied implementation, all in the validating code rather
than the API surface:

- The offscreen check compared half-float pixels with `memcmp`, which fails on
  the 3090 Ti for a correct image: the encoding path returns -0.0 (0x8000) for the
  zero green channel where WARP and the AMD integrated adapter return +0.0
  (0x0000). It now decodes the halves and compares with a tolerance.
- `Device::wait` is bounded and polls `GetDeviceRemovedReason` instead of waiting
  `INFINITE`; `Frame` latches recording/dead state so a failed submit cannot let
  `begin()` reset an allocator the GPU still reads; `Surface` records a fence via
  `retire()`, drains it on destruction, keeps requested separate from actual and
  bounds its descriptor indexing.
- The classifier bounds reads by the declared header length, so a padded or
  sliced container is not rejected as invalid.

Not established by any of this: physical HDR or PQ output correctness, anything
about presentation (the swapchain is constructed and never shown), the D3D11
comparison, and recovery from device removal.

References: Microsoft Learn [swap chains](https://learn.microsoft.com/en-us/windows/win32/direct3d12/swap-chains), [composition creation](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgifactory2-createswapchainforcomposition), [composition device 2](https://learn.microsoft.com/en-us/windows/win32/api/dcomp/nf-dcomp-dcompositioncreatedevice2), [D3D11 porting](https://learn.microsoft.com/en-us/windows/win32/direct3d12/porting-from-direct3d-11-to-direct3d-12), [DXC releases](https://github.com/microsoft/DirectXShaderCompiler/releases), [FXC to DXC](https://github.com/microsoft/DirectXShaderCompiler/wiki/Porting-shaders-from-FXC-to-DXC), [D3D12MA](https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator).

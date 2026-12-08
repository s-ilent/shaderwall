# D3D12 single-output experiment (stage 2)

Baseline `c77f62f422cdf20c30f75085a0572068b4fbb3df`, after the stage-1 patch.
No production backend switch. Build is opt-in. The experimental executable
uses the real single-output code in `src/main.cpp`; it is not a second host,
pacer or benchmark harness. The D3D11 binary still builds by default.

## Scope

- Hardware adapter resolved by the selected monitor's GDI name.
- Existing DXGI / DirectComposition surface path from stage 1; actual Present.
- FXC SM5, existing fullscreen vertex source and native `swnative::wrap`.
- Native b0/b1/b3/b4/b7 register layout; root CBVs point to 256-byte-aligned
  regions of one persistently mapped upload resource, divided by backbuffer.
  This avoids shader-visible descriptor heaps for the texture-free first slice
  and avoids root-constant dynamic indexing restrictions for legacy bytecode.
- Existing DXBC binding validation, parameter schema/packing, cursor and
  exposure handling, static classification and colour transport selection.
- SDR-authored shaders can render to SDR8, SDR10, relative-linear SDR16,
  scRGB HDR or packed PQ HDR, using the existing fallback rules. Authored HDR
  shaders that require the host's 33^3 LUT are deliberately rejected until
  the LUT executor is ported. Graphs/packages are also rejected; neither is
  silently approximated or passed to D3D11.
- A frame is admitted only after the DXGI reservation and the corresponding
  backbuffer allocator/upload fence are ready. While waiting for a GPU slot,
  use an event with a bounded message-aware wait, retaining the DXGI
  reservation and returning control to the existing pause/host checks.
- GPU timestamps: independent 16-slot ring, query resolve and fence-gated
  readback, using the existing report callback and adaptive FPS observer.
  The timestamps enclose the fullscreen draw, not Present, and no per-pass
  data is fabricated. A full ring skips samples rather than stalls.
- Shader reload validates, compiles and creates the candidate PSO first.
  Replace only after the previous submission completes. Surface changes
  create a candidate swapchain and PSO, drain the queue, change composition
  content and commit; failed publication attempts restore the previous visual.
  These are synchronous, single-output-only transitions. Move to deferred
  retirement before integrating independent multi-output rendering.
- The same existing host-recovery, coverage and workload checks, message
  pump, high-resolution pacing, CLI and benchmark reporting are reused.
  Device errors are not silently ignored. Recovery remains unvalidated.

## Build and test

Apply stage 1 and its native fixes first. Apply this patch on that branch
with `git apply --check` then `git apply`. Resolve conflicts against the
native fixes; do not revert their correctness changes. `verify --quick`
remains required before commit. Its ordinary build does not prove this
optional target; explicitly compile it in addition.

```bat
zig build -Dtarget=x86_64-windows-gnu -Dd3d12-probe=true -Dd3d12-experiment=true --prefix build
build\validation\d3d12_native_layout_test.exe
```

Use the same build configuration and machine for baseline and experiment.
The executable is `build\bin\ShaderWallD3D12.exe`; it is not a release target
or configured to start at login. Do not run alongside a resident wallpaper
or screensaver. Preview first; then supervised wallpaper tests.

```bat
build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\aurora.hlsl --sdr --preview --fps 20 --scale 0.5 --seconds 10 --d3d12-debug
build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\aurora.hlsl --sdr --monitor primary --fps 20 --scale 0.5 --seconds 30 --stats --d3d12-debug
build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\static-gradient.hlsl --sdr --monitor primary --fps 20 --scale 0.5 --seconds 20 --stats --d3d12-debug
```

On an HDR-enabled display, repeat Aurora with `--hdr --fp16-hdr`, and with
`--hdr --packed-hdr`. Confirm actual format and encoding, including fallback.
A regular preview is intentionally SDR, so it does not test physical HDR.
Repeat with a temporary copy of a real profile and non-default Aurora
parameters, and exercise an invalid then valid source reload on a temporary
shader file. Check coverage/pause and resume, static invalidation, cursor
where applicable, and Explorer recovery under supervision. Stop the normal
wallpaper first, and use explicit duration or Ctrl+C. Do not change persistent
user settings. Record debug messages before/during teardown; the debug check
in the experiment covers the last healthy renderer before final destruction,
not all earlier recovered renderer instances.

## Comparison

After native acceptance, repeat with both `ShaderWall.exe` and
`ShaderWallD3D12.exe` using `--no-config --shader ... --sdr --monitor primary
--fps 20 --scale 0.5 --benchmark --repeat 3 --phase-seconds 60 --warmup 15
--output DISTINCT_PREFIX`. Disable debug for measurement. Minimize the console
and keep the desktop and display configuration identical. Use the existing
benchmark schema and preserve all CSV and source snapshots. Record adapter
LUID, actual transport, resolution, shader source/wrapper and compiler version;
verify bytecode identity separately (e.g. instrument the shared FXC output).
The native HLSL paths use the same compile function but binary identity has
not yet been checked. Report CPU, working set, GPU time and adapter-wide power
with the limitations already documented in PERFORMANCE.md. No claim of API
benefit is justified without native comparison.

## Checks executed here

`clang++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined`
for the portable native upload-layout test and the stage-1 shader-container
test: both passed. Alignment, slot separation, parameter padding/zeroing and
bounds tested; these are CPU-only checks, not GPU validation.

Windows-native build, WARP/hardware execution, full project verify, patch
application to a full repository checkout, visual tests and benchmarking
have not been performed. No GitHub branch was written from this environment.

## Next gate

Native debug-layer-clean single-pass wallpaper and comparative DXBC results.
Then port the existing LUT baker (reuse shader math and target cache keys),
followed by graph resources, mip generation, feedback and shared immutable
resources. Introduce a small retirement queue before integrating multiple
monitors. Do not enable DXC by default or expand a general-purpose RHI in this
stage. Keep the D3D11 editor and resident backend intact until acceptance.

References: Microsoft Learn, Direct3D 12 Swap Chains, Root Signatures Overview,
Using Descriptors Directly in the Root Signature, Porting from D3D11 to D3D12.

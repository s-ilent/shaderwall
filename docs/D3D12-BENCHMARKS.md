# Phase 8: comparative desktop measurements

Observed branch head when this work began: `781ec2520c2a464b6a167f10dbdf215b7df15fe3`
(phase 5 integrated). Complete native phase 6 and visible presentation validation before
running ABC. Stage 7 is not needed for this single-output desktop benchmark. Do not merge
or change the product default on the basis of a compile result or this harness alone.

## Integration

Apply the additive patch, then generate the small controller diff against the actual
checkout. The generator fails closed on changed anchors; reconcile semantically, not by
undoing native fixes. The C++ capture is enabled only by the comparison runner's child
process environment (`SHADERWALL_BENCH_IDENTITY=1`); otherwise no identity files are written.

```bat
git apply --check PATH\shaderwall-d3d12-stage8.patch
git apply PATH\shaderwall-d3d12-stage8.patch
python tools\benchmark_identity_integrate.py > build\benchmark-identity.patch
git apply --check build\benchmark-identity.patch
git apply build\benchmark-identity.patch
python tests\test_compare_backends.py
```

Ensure build exists before redirection. Use Command Prompt or an explicit UTF-8/no-BOM
redirection in PowerShell. Compile the small C++ portable test with C++17 as part of local
verification (e.g. `clang++ -std=c++17 -Isrc tests/benchmark_identity_test.cpp -o ...`).
Run it with a *nonexistent* temporary directory as its only argument.
Run verify --quick before committing and verify --full before declaring the unit complete.

## Why reuse the existing benchmark

`main.cpp`, `metrics.h`, `report.h`, and `telemetry.h` already implement seven bracketed
phases per repeat with `--resident`: idle, solid, idle, shader, idle, resident, idle.
The shader and solid phases intentionally force animation even for static shaders; the
resident phase primes one frame during warmup, then keeps the renderer alive without
presenting. It is not a test of real-world static-latch correctness, which must pass
separately. Idle here is a process with no renderer, not an absent-process baseline.
The script introduces no new per-frame instrumentation, queues, NVML integration, or
resident threads. Capture occurs at phase setup, before phase timing starts.

A: D3D11/FXC SM5. B: D3D12/FXC SM5. C: D3D12/DXC SM6.0 (same source, not native16).
A/B must match the captured vertex and every wallpaper pixel pass byte for byte. B/C
must have identical wrapped-source hashes, resource plan/assets, monitor, render extent,
actual output format/color space and shader display constants. Captured wrapped source is
reconstructed with the current wrapper functions, not compiler-internal preprocessed IR.
The pass bytes themselves come from successful renderer installation. Cache-loaded graph
programs are captured as consumed. A/B compares the *implementations* including implicit
D3D11 versus explicit D3D12 resource handling; it does not imply identical internal
mipmap or LUT execution code. B/C includes the fullscreen vertex compiler change, too.

The capture writes actual per-phase bytes and encoded asset faces (potentially substantial
disk usage for large packages), a graph topology description, display constants and LUID.
Only the provided native HLSL/SWG profile cases are supported by this analyzer. No claim
about arbitrary raw imported shader pairs. The runner hashes all input executables, source
files, pinned DXC DLLs and the manifest before executing, rechecks before each block,
and records Windows/driver/power scheme and invocation. The manifest hash check does
not replace provisioning/Authenticode checks or native PSO validation. For C the manifest
must match the phase-6 pin; if that pin changes intentionally, update the comparison lock.

## Run on the reference hardware

Build Release with the appropriate stage-6 options, using one worktree/commit for all
three binaries. Confirm ordinary and GPU-based debug validation passed separately.
Do **not** enable debug validation for timings; ensure no external forced debug layer.
Use a fixed display topology, resolution, refresh rate, HDR mode, power policy, GPU driver,
reference white and peak settings. Close other ShaderWall processes, video playback,
games, GPU-intensive browsers and overlays. Keep the selected desktop uncovered.
Do not disable system protections, change clocks, or kill any existing processes.
The script checks tasklist before each block; it is not a guarantee of system idleness.
Do not interact with the desktop during measurements. Note active displays, refresh,
HDR state, GPU temperature/ambient conditions, driver and any unusual background work.
It is fine to stop after a block; incomplete runs remain recorded and are rejected.
The runner launches the actual wallpaper application, not a headless proxy.

Dry-run plan (no desktop action):

```bat
python tools\compare_backends.py run --profile smoke --backends AB --rounds 1 --phase-seconds 15 --warmup 5 --out build\compare-smoke-ab
```

Start with AB before requiring DXC, then ABC after runtime validation:

```bat
python tools\compare_backends.py run --profile smoke --backends AB --rounds 1 --phase-seconds 15 --warmup 5 --out build\compare-smoke-ab --execute --note "record actual display/driver configuration"
python tools\compare_backends.py run --profile smoke --backends ABC --rounds 1 --phase-seconds 15 --warmup 5 --out build\compare-smoke-abc --execute --note "record actual display/driver configuration"
python tools\compare_backends.py run --profile core --backends ABC --rounds 3 --phase-seconds 45 --warmup 15 --out build\compare-core --execute --note "record actual display/driver configuration"
```

Use unique output directories. Default monitor is primary, with `--monitor N` if needed.
Default bin/shader paths are `build/bin` and `shaders`; override with `--bin`, `--shaders`.
`core`: Aurora, Static Gradient, Horizon, HDR Aurora tone-mapped to SDR, Culture graph.
`extended`: Aurora 10/20/30/60 FPS at half/full scale, HDR Aurora SDR/relative-linear/scRGB/PQ,
Culture half/full scale. Extended requires an actual compatible HDR output; it rejects
SDR or scRGB fallback when PQ was requested. Run the HDR cases only after physical HDR
setup and validate the actual result separately. The suite does not toggle Windows HDR.
Three ABC rounds rotate first/second/third positions, six balance the reverse order too.
A single smoke round is a plumbing check, not a decision-grade benchmark. Default
cooldown is 20 seconds; choose longer if thermals or power-state settling require it.

## Evidence and rejection policy

Each run includes stdout, status, command, source snapshot, report JSON, frame and
telemetry CSV, and binary identity evidence. `comparison.json` contains raw summaries of
accepted metrics, per-run rejection reasons and per-round paired deltas. `comparison.csv`
contains median, minimum, maximum, sample count and individual paired differences.
Positive delta means B exceeds A (or C exceeds B); negative is not automatically better
for presentation rate. All reported observations are from successful matched blocks.

```bat
python tools\compare_backends.py analyze build\compare-core
```

Reject incomplete processes/reports, mismatched phases or actual formats, source,
bytecode, adapter, monitor, dimensions, display constants or resource topology; missing
identity evidence; pause >0.1 s; phase duration outside max(1 s,5%); active cadence more
than 2% from target; GPU timing coverage below 95%, rejected samples, or missed deadlines
above max(1,2% of presents); unprimed or presenting resident phase. Check CSV event counts
and identities against report counts, and raw board-power means against summaries.
Timing data may arrive after its original present event; join by phase/frame.
Missing NVML or insufficient samples does not become zero watts; power metrics are null.
A bracket drifting more than 5 W excludes incremental-power and energy estimates only.
Thresholds are initial engineering acceptance choices, not proven statistical noise floors.
Do not silently loosen them to get a result; investigate and report rejections first.

Compare board watts, bracketed incremental watts, incremental joules per present, CPU
one-core utilization, CPU submit time, present-call time, working set, local VRAM, GPU draw
mean/p95, per-pass means, frame-interval p95, clocks, and presentation rate. Preserve negative
power deltas. A present call is not proof of physical scanout. NVML board power is whole
GPU power, not wall power or per-process power. CPU and VRAM values use existing counters;
working set is not private committed memory. GPU time is not end-to-end DWM or display
latency. Report measured effect relative to between-round variance; don't count correlated
frames as independent experiments or claim significance from three repetitions. GPU timing
boundary definitions must be reviewed for graph mip/initialization costs; compare within
identical steady-state workloads. Report absent metrics instead of manufacturing them.

## Follow-on measurements (not automated by this runner)

- Actual static wallpapers with no forced continuous override; compare no presents after
  the first frame, CPU residency, wakeups and board power. Covered pause and lock/off
  behaviours require separate native tests; don't infer them from the resident phase.
- Two outputs on one adapter (different 20/30 Hz rates, independent pause and shader
  switching, same graph with shared assets). Use existing multi-controller diagnostics,
  per-output cadence, adapter memory and independent external process/board telemetry.
  The single-output JSON harness deliberately does not synthesize these numbers.
- Editor hover and no-hover residency, thumbnail generation, screensaver modes.
- A no-ShaderWall-process desktop baseline and external power meter if available.

## Optimization gates (phase 8B)

First identify expensive passes with the baseline measurements. No precision changes
are included here. Keep B/C source identical; create a fourth D variant only after a
specific candidate is chosen. Start with expensive ALU portions in a procedural shader,
not HDR tone mapping, camera transforms, long-running time or accumulated feedback.
Native `float16_t` needs SM6.2 + native16 capability and `-enable-16bit-types`; min16float
alone is not proof of native 16-bit arithmetic. Inspect DXIL and (where available) vendor
ISA/register occupancy, compare deterministic pixel readbacks across times/parameters/
resolutions and feedback sequences, and inspect HDR/highlights for instability. Record
source diff, compiler flags, adapter capabilities and actual code identity. Wave ops are
not a default optimization for independent pixel shaders; only adopt when the algorithm
has a provable cross-lane workload and handles differing wave sizes. Repeat the paired
power/cadence/time tests with the D variant. Any improvement must exceed measured noise,
with no unacceptable visual or resource regression. No automatic D3D12 promotion.

## Current validation boundary

Linux: portable capture test compiled and executed with warnings-as-errors and ASan/UBSan;
Python synthetic reports exercise success, invalid identities, cadence/pause/completion,
missing telemetry, negative deltas and counterbalancing. No Windows renderer was run here.
The integration generator uses known source anchors and may need reconciliation after
Codex's native phase-6 edits. No DXC or D3D11/D3D12 performance claims are made.

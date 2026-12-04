# ShaderWall 0.2 — benchmark candidate

A small native C++17 / D3D11 / DirectComposition host. No browser, networking, installer, registry changes, background service, or third-party runtime. Windows 10/11 x64, with current Windows SDK headers. **0.1 baseline:** Codex compiled and ran the corrected renderer on Windows 11, confirmed Progman embedding and 3840×2160 geometry, valid/invalid hot reload and steady 20 Present calls/s. The user confirmed low GPU usage. Visual correctness, coverage/lock/sleep behaviour and clean power deltas were not established by the automated run. **0.2 is a source candidate:** portable tests pass; the new Windows code has not been compiled or executed here.

## Build and run

Quit Strata and any other wallpaper engine first. Extract the archive, open an x64 Native Tools Command Prompt for Visual Studio (Desktop development with C++ workload and Windows SDK), and change to this directory:

```bat
build.cmd
ShaderWall.exe --preview --seconds 15
ShaderWall.exe --list
ShaderWall.exe --shader shaders\aurora.hlsl --fps 20 --scale 0.5
```

Default monitor is the primary display; use `--monitor 1` (or the index printed by `--list`) to choose a different one. One monitor per instance. `--preview` is a small ordinary borderless test window; click it and press Escape to exit, or press Ctrl+C in the console. Ctrl+C also stops wallpaper mode. `--seconds 60` makes a bounded test. Run from this directory so the default shader path resolves. No administrator rights required or recommended.

If the wallpaper covers icons, is invisible, or does anything unexpected, exit immediately. The shell embedding relies on undocumented Explorer behaviour. The program does not change the static wallpaper, but it requests a WorkerW shell layer. Restart Explorer if the desktop fails to repaint. `--preview` bypasses shell embedding for diagnosis. Display changes and destroyed host windows stop the program; restart manually. No autostart or automatic recovery yet.

## Editing shaders

Edit `shaders/aurora.hlsl` in place while running. Changes are checked every 250 ms, and a failed reload retains the previous shader. All shaders are HLSL Shader Model 5, with this Shadertoy-like contract:

```hlsl
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv = fragCoord / iResolution.xy;
    fragColor = float4(uv * .15, .025, 1);
}
```

Injected uniforms: `float3 iResolution` (internal size, z=1), `float iTime` (seconds since active rendering began, pauses excluded), `float iTimeDelta`, `uint iFrame`. Pixel coordinates start at bottom left and use pixel centres. Output is clamped to SDR RGB [0,1], alpha forced to one; Windows handles desktop HDR composition. No GLSL translation, textures, multiple passes, user includes, mouse, audio, or HDR output yet. The sample shaders intentionally use low luminance; `solid.hlsl` is a near-zero-cost diagnostic, not recommended as a permanent wallpaper.

## Performance design

- A fullscreen triangle, one shader pass, no full-resolution intermediate buffer.
- A flip-model composition swapchain at the actual internal rendering resolution. DirectComposition scales it to monitor size; DWM still has composition costs.
- Deadline-based cadence with a high-resolution waitable timer and message-aware waits; no catch-up burst. Codex measured 16.1 FPS before the correction and 20.0 FPS after it. Paused polling uses ordinary 250 ms waits; failed timer setup falls back with a warning. DXGI waitable frame-latency object with queue depth one, Present(1,0).
- At 3840x2160, scale .5 / 20 FPS = 1920x1080 / 20 FPS = 41.47 million shader pixels/s, vs 995.33 million at full 4K120 (24x reduction). This is arithmetic, not a GPU benchmark.
- Pause when the foreground window covers at least 95% of the selected monitor work area, or the session is locked / display is off. Foreground coverage is a heuristic; non-foreground occlusion, multiple partial windows and virtual desktops aren't handled. `--no-pause` disables foreground coverage only. Power/session registration depends on Windows.
- Console reports Present calls/s every five seconds (not actual scanned-out frame rate). Optional instrumentation adds CPU/GPU timing and power telemetry.

## First validation on the RTX 3090 Ti

Use a separate PowerShell window to record GPU counters. Keep display settings, other applications and HDR mode unchanged. Minimize the monitoring window while measuring wallpaper mode so it doesn't trigger the foreground pause heuristic.

```powershell
nvidia-smi --query-gpu=timestamp,pstate,power.draw,clocks.gr,clocks.mem,utilization.gpu --format=csv -l 1
```

Compare at least 60 seconds for each configuration:

1. Static desktop baseline; no wallpaper engine.
2. `ShaderWall.exe --shader shaders\solid.hlsl --fps 20 --scale 0.5 --seconds 90` (minimize console).
3. Same command with `aurora.hlsl`.
4. Same command with `--fps 10 --scale 0.25`.
5. Maximize a window on the wallpaper monitor: Present rate should reach zero after transition. Restore it: rendering should resume.
6. Lock the session / let display sleep, then resume. Inspect logs; don't treat an unavailable notification as a confirmed pass.
7. Edit the shader with a syntax error: previous image should survive. Correct it: reload should succeed.
8. Confirm icons, taskbar, Win+D, clicks, and normal applications work. Exit and confirm normal wallpaper returns.

Report watts and GPU clock/P-state as well as utilization. No target power or runtime compatibility is claimed until these tests pass. Stop if the GPU is unexpectedly busy.

## Test the portable pacing functions

```bat
cl /nologo /std:c++17 /EHsc pacing_test.cpp /Fe:pacing_test.exe
pacing_test.exe
```

Linux: `c++ -std=c++17 pacing_test.cpp -o pacing_test && ./pacing_test`. Five assertions check regular and missed deadlines, minimum wait rounding, expired deadline and maximum wait. This does NOT compile or validate Windows APIs or D3D shaders.

## References

- Microsoft DXGI flip model: https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/for-best-performance--use-dxgi-flip-model
- Microsoft composition swap chain: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgifactory2-createswapchainforcomposition
- Microsoft frame latency waitable object: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_3/nf-dxgi1_3-idxgiswapchain2-getframelatencywaitableobject
- FeatherWall architecture notes on the raised desktop topology: https://github.com/RitvikDayal/featherwall/blob/main/docs/architecture.md

## New in 0.2: built-in performance instrumentation

No changes to the shader contract, GPU draw topology, desktop host discovery, composition scaling or Present(1,0). No DLLs from third parties are bundled. Ordinary wallpaper mode does not allocate timestamp queries, initialize CUDA/NVML, sample process/VRAM counters, or write benchmark files.

```bat
ShaderWall.exe --stats --seconds 60
ShaderWall.exe --benchmark --repeat 1 --phase-seconds 12 --warmup 3 --output smoke
ShaderWall.exe --benchmark --shader shaders\aurora.hlsl --fps 20 --scale .5
ShaderWall.exe --benchmark --resident --repeat 1 --output resident-test
ShaderWall.exe --benchmark-sweep --repeat 1 --output sweep
```

- `--stats`: rolling five-second console summaries, with GPU query timing, CPU submission/Present duration, frame intervals, process CPU (percentage of one logical core), working set, GPU board watts, and diagnostic counters. No CSV/JSON files. Pending GPU timing results across a reporting boundary can be discarded rather than attributed to the wrong window.
- `--benchmark`: idle → solid → idle → shader → idle, repeated three times by default. Each phase lasts 60 seconds (first 15 discarded). About 15 minutes of phase time plus setup. `--resident` appends a one-frame retained-surface phase and another idle phase per repeat; renderer remains resident but makes zero measured Present calls. This is not an automatic occlusion test.
- `--benchmark-sweep`: scales .25/.5/1.0 crossed with 10/20/30/60 FPS, one repeat per configuration by default (about 60 minutes plus setup). Specify `--repeat` for more repeats. `--fps` and `--scale` select the single-configuration benchmark; sweep uses its fixed grid.
- `--phase-seconds N`: 5–600, including warmup. `--warmup N`: nonnegative and leaves at least three seconds for measurement. `--repeat N`: 1–20. `--resident` requires warmup >=2. A 12-second smoke test checks plumbing, not accurate power.
- `--no-telemetry`: omit vendor power/clocks/utilization queries, while retaining GPU timestamps and other process counters. Use for testing without NVIDIA drivers and separating telemetry overhead.
- `--output prefix`: default timestamp/PID prefix in current working directory. Existing CSV/JSON files are not overwritten. Use a fresh prefix. Benchmark uses wallpaper mode, not preview; `--seconds` and `--stats` cannot be combined with benchmark. Ctrl+C terminates normally and saves a partial report; exceptions may leave only the last phase checkpoint and buffered CSV.

### What the measurements mean

A 16-slot D3D11 timestamp ring brackets Draw(3,0). Queries are read using DONOTFLUSH, never synchronously waited on. Disjoint/invalid results, exhausted slots and pending results at phase end are reported. This interval is GPU draw execution time, NOT end-to-end composition time. CPU submission includes state updates, Draw and optional timestamp submission; Present duration is measured separately. Frame intervals are between submission starts, excluding first frame/resume/measurement boundaries. Missed deadlines count whole elapsed target periods beyond the scheduled deadline when Present returns; they are not measured scanout drops.

NVML is dynamically loaded only with instrumentation and telemetry enabled. The actual D3D11 adapter LUID is matched to the CUDA driver's device LUID, then NVML uses the matching PCI bus identifier. No CUDA context is created. Ambiguous/missing matches and unavailable metrics produce nulls, not guessed device indices or zeroes. NVML/CUDA initialization can itself affect driver power state; both are initialized before benchmark warmup and NVML stays loaded across phases. `--no-telemetry` is useful for a controlled comparison. Windows process and DXGI local memory counters are sampled at about 1 Hz; local memory is DXGI process usage, not all board VRAM. Board power includes unrelated applications and DWM; it is not per-process power, monitor power, or wall power. AMD/Intel power telemetry is not implemented.

Each idle phase hides the wallpaper window and destroys the D3D device, swapchain, context, queries and composition objects; the ordinary desktop background returns. The benchmark process and its monitoring/control window stay alive. This is a **renderer-released** baseline, not a process-exited baseline; measure an external fully exited baseline if needed. The resident phase keeps the device and last presented surface alive but freezes after one frame during warmup. `solid` uses the exact colour of the bundled diagnostic shader; shader source is snapshotted once before benchmarking (no live reload during measurement).

Power estimates are active phase mean minus the average of its two adjacent idle means. Negative deltas are retained. At least three power samples per phase, complete bracketing phases, no detected pause during measurement, and active Presents (or a primed resident surface) are required. The before/after idle difference and standard deviations help identify drift. Large drift/noisy data mean inconclusive results; the benchmark does not automatically prove causality or detect every unrelated workload. Do not compare measurements taken with changing HDR, refresh, display topology or desktop content. Minimize the console, stop Strata/other wallpaper hosts, leave desktop visible and refrain from using the machine. Disable sleep temporarily only if needed and restore it afterwards. The existing pause heuristic remains active unless explicitly overridden; a detected pause makes the bracketed delta unavailable. Do not use `--no-pause` for a real occlusion test.

### Outputs

- `PREFIX-frames.csv`: present records and asynchronous GPU records joined by phase + frame. Empty cells mean missing/not applicable. GPU completion order can differ from submission order.
- `PREFIX-telemetry.csv`: sample time relative to measurement start, board metrics and process counters.
- `PREFIX-summary.json`: phase configuration, output dimensions, input path, completion, sample counts, means, sample SD, linearly interpolated percentiles, timing diagnostics, paired power deltas, repeat aggregates and idle drift. `null` denotes missing data. Shader source copy: `PREFIX-shader.hlsl`.

GPU queries pending when a renderer is destroyed are discarded and counted. CSV rows and summaries only include measurement-window data; benchmark output is refreshed after each completed phase. Do not treat an interrupted run as complete.

## 0.2 Windows validation handoff

1. Keep the original validated 0.1 binary and source; compile this separately with `build.cmd`. Check `--help`, `--list`, `--preview --seconds 15`, and ordinary wallpaper at .5/20 FPS. Confirm 20 Presents/s and visual correctness manually (no desktop capture). Verify no NVML/CUDA load and no new output files in ordinary mode.
2. Run `--stats --seconds 60 --no-telemetry`, then `--stats --seconds 60`. Verify finite GPU timing with constant and aurora shaders; compare timestamp sample count and cadence, check no GPU stalls. Record telemetry match/status and compare with `nvidia-smi` for the same physical device. Missing telemetry must not stop rendering.
3. Run the 12 s smoke benchmark above with telemetry enabled and a second one with `--no-telemetry`. Verify 5 complete phases, 0 idle Presents, idle renderer absent, active Present rates near requested, raw CSV/JSON consistency, missing power null in the disabled case, no query hangs, original wallpaper restored at exit. Confirm Ctrl+C partial output, no orphaned wallpaper; repeat with `--resident` (7 phases, resident zero measured Presents, primed true). Test fresh prefix and duplicate prefix rejection.
4. Run single-config 60 s/15 s/3-repeat benchmark with desktop inactive, then a sweep as appropriate. Record independent PresentMon or equivalent cadence if available, clocks, power variation and temperature. Compare ordinary 0.1/0.2 and instrumented 0.2 at identical settings using an external sampler. No low-power claim based solely on GPU utilization. Keep raw files.
5. Verify the original manual 0.1 items: icon/input/Win+D behavior, occlusion pause/resume, lock/unlock, display off/on and hot reload. Confirm benchmark never reloads a changed shader mid-run. Verify a covered measurement phase invalidates the power delta. Check target/display change exits cleanly; recovery remains deferred. No screen capture without explicit permission.
6. Record build warnings and actual values; do not treat the portable tests as Windows validation. Stop and fix defects rather than layering features on an unverified candidate.

## Portable 0.2 tests

`metrics_test.cpp` (18 assertions), `pacing_test.cpp` (5 assertions) and `report_test.cpp` plus `check_report.py` (serialization/aggregation integration). They compile independently of Windows APIs. Example on Linux:

```sh
c++ -std=c++17 -Wall -Wextra -Werror metrics_test.cpp -o /tmp/sw-metrics && /tmp/sw-metrics
c++ -std=c++17 -Wall -Wextra -Werror pacing_test.cpp -o /tmp/sw-pacing && /tmp/sw-pacing
c++ -std=c++17 -Wall -Wextra -Werror report_test.cpp -o /tmp/sw-report
p=$(mktemp -d)/report; /tmp/sw-report "$p" && python3 check_report.py "$p"
```

Additional references: Microsoft D3D11_QUERY / D3D11_QUERY_DATA_TIMESTAMP_DISJOINT, NVIDIA NVML device queries, CUDA Driver API device management (cuDeviceGetLuid and cuDeviceGetPCIBusId). No SDK dependency added. 0.2 deliberately defers GLSL, auto-adaptive quality, HDR, screensaver, Linux, tray GUI and Explorer restart recovery.

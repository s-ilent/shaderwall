# Automatic workload suspension and adaptive performance (0.9.0 RC2)

## Default policy — no game list required

Existing profiles gain `pause_gpu=true` unless they explicitly opt out. No configuration
or window size requirement. New profiles default to `pause_fullscreen=false` and an
empty `pause_apps`; older profiles that explicitly saved fullscreen or executable rules
retain them. To use only automatic workload detection for an existing profile:

```bat
ShaderWall.exe --multi --pause-gpu --no-pause-fullscreen --pause-apps ""
```

Add `--save-settings` to persist these settings. For a single-output profile omit
`--multi`. To disable automatic detection, use `--no-pause-gpu` or `pause_gpu=false`.
`--no-pause` only disables the original per-monitor foreground coverage rule.

## Automatic detection

A low-priority worker samples Windows WDDM `GPU Engine(*)/Utilization Percentage`
using PDH's English-counter API and wildcard formatted arrays. There is no vendor DLL,
admin requirement, ETW trace session, process injection, game catalog or cloud service.
The main render loop observes the worker's atomic result; PDH collection does not run
on the rendering thread. A first sample warms up the rate counter, then sampling is
approximately once per second. Every valid 3D/compute/CUDA/graphics instance is
considered across adapters. Copy and video decode/encode engines do not trigger by
themselves. Exclude ShaderWall's own PID, the shell PID, DWM and other sessions. Use the
busiest individual engine for each process, not a sum of unrelated engines.

* Trigger on a foreground process using at least 3% of an eligible engine or any other
  same-session process using at least 15%. Thresholds are initial conservative defaults,
  not tuned from hardware data. No check of fullscreen or window dimensions is involved.
* Suspend every wallpaper output until eight seconds of valid quiet samples have
  elapsed, plus the existing 500 ms pause debounce. Active background workloads also
  suspend wallpapers, even after switching away. A lightweight or idle game can fall
  below these thresholds; this is a workload detector, not an authoritative game detector.
* The first warm-up temporarily suspends submissions. Unavailable counters log a warning,
  retain recent workload suspension for at most ten seconds of invalid observations,
  and retry after five seconds. Unknown is not reported as measured idle. If the provider
  blocks, its thread may remain in the provider; shutdown joins the thread, not a hard
  realtime timeout. Threshold tuning and sampling overhead require real hardware testing.
* Foreground detection uses the HWND's process ID; a renderer hosted by another process
  can instead meet the background threshold. Browsers, editors and compute tasks can
  trigger legitimately. Video playback can still trigger if it also uses the 3D engine.
* Global pause rules are ORed across defaults and all configured outputs. The optional
  explicit executable list matches basenames, not paths, and fullscreen heuristics are
  retained only for opt-in compatibility. Neither is required for ordinary operation.
* During global suspension, no new wallpaper draw/Present, reload or reattachment.
  The last frame and resources remain resident, animation and feedback state survive
  unless recovery invalidates the device. Previously submitted work is not preempted.
  The single-output path can still create initial resources before its first pause check.
* Benchmarks and explicit preview bypass automatic detection and retain fixed cadence.
  The screensaver renderer is unchanged. DWM composition and panel power are outside
  ShaderWall's control.

References: Microsoft DirectX blog, [GPUs in Task Manager](https://devblogs.microsoft.com/directx/gpus-in-the-task-manager/);
[PDH formatted counter arrays](https://learn.microsoft.com/en-us/windows/win32/api/pdh/nf-pdh-pdhgetformattedcounterarrayw),
[English counter paths](https://learn.microsoft.com/en-us/windows/win32/api/pdh/nf-pdh-pdhaddenglishcounterw).

## Adaptive budget

`gpu_budget` is measured aggregate GPU timestamp milliseconds per second **per output**,
0 disables, accepted range 0..1000. 50 ms/s corresponds to a nominal 5% GPU execution time duty cycle (not actual utilization, GPU power, or a priority reservation).
Configured FPS is a ceiling, and the controller estimates `budget / measured ms/frame`.
A costly sample lowers the rate immediately; the peak-sensitive estimate decays and
rate rises by up to 10% after eight cheap samples. Minimum rate 0.25 FPS. If that floor
still exceeds the budget, the target is unsatisfied. It cannot preempt a costly draw.
No resolution changes, render graph rebuilds or added render passes. Budgets on two
monitors add together on a shared adapter. Changing cadence also changes simulation
step timing for feedback shaders; no fixed-step simulation guarantee.

When enabled, use the existing nonblocking D3D11 aggregate timestamp ring (no NVML
required). For ordinary live multi-output rendering no per-pass queries are allocated.
Stats mode retains full diagnostic timings. Static shaders do not need budget samples
unless forced continuous (stats can measure their initial draw). If query creation
fails, warn and retain the configured FPS; if samples become unavailable the last
estimated rate remains in use. Reload/recovery resets the controller; late samples
from a previous shader are rejected by frame watermark. Benchmark mode ignores the
budget. `--continuous` disables render-once only, not adaptive scheduling.

Example estimates with a 50 ms/s budget and 20 FPS ceiling:

| measured ms/frame | target FPS (steady estimate) |
|---:|---:|
| 0.025 | 20 |
| 2.5 | 20 |
| 5 | 10 |
| 10 | 5 |
| 25 | 2 |

## Validation

Run `validate_release.cmd ..\ShaderWall-validation-0.9`, which includes `validate_performance.cmd`
after graph compilation. The performance validator checks portable policy, same-session
process enumeration using its own executable, negative-coordinate fullscreen geometry,
valid WDDM PDH GPU-engine samples, exclusion of the current process, sampler cancellation,
and real hardware aggregate-only offscreen graph timing/readback. No visible window
or foreground manipulation. `validate_settings` tests temporary profile CLI roundtrip.

With explicit permission only, use existing Dell/Spectrum profile copies and verify:
1. Use an isolated profile with `pause_gpu=true`, `pause_fullscreen=false`, and
   `pause_apps=`. Confirm both outputs pause during an actual GPU workload, including
   windowed/borderless games and a background compute workload. Do not manipulate focus.
2. Observe Alt+Tab, lightweight games and idle menus; report misses and false positives
   rather than claiming universal game recognition. Verify eight-second quiet hysteresis,
   no lost DXGI readiness or time jump, and measure idle sampler CPU overhead.
3. A known heavy shader with multiple budgets, then a cheap shader. Verify effective
   cadence, sample counts and GPU cost; test missing/disjoint timestamp handling,
   static latch, feedback persistence and reload. Benchmarks must remain fixed cadence.
4. Keep desktop interaction and power measurements supervised. Do not infer zero
   total GPU use, power savings or a hard utilization cap from zero Present counts.

No adaptive resolution, VRAM eviction or GPU-wide budget allocator in this candidate.

RC3 extends `pause_gpu=true` with automatic installed Steam application recognition and replaces normal foreground-only occlusion with cached multi-window union coverage. See [visibility and recognition](VISIBILITY-RECOGNITION.md) for the new policy and limitations.

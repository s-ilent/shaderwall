# Performance

ShaderWall can suspend wallpaper rendering while other work uses the GPU, cap the GPU time a wallpaper consumes, and lower render scale when a budget is tight. All of these are optional and are reported honestly: a measured decision is a heuristic, not a hardware guarantee.

## Workload suspension

`pause_gpu=true` is the default for existing and new profiles. A low-priority worker samples Windows WDDM `GPU Engine(*)/Utilization Percentage` through PDH's English-counter API. There is no vendor DLL, administrator requirement, ETW session, process injection, game catalogue or cloud service.

| Rule | Value |
|---|---|
| Foreground process | At least 3% of an eligible 3D, compute, CUDA or graphics engine. |
| Background process in the same session | At least 15% of an eligible engine. |
| Resume | Eight seconds of valid quiet samples plus the existing 500 ms debounce. |
| Sampling | About once per second after one warm-up sample; the render thread only reads the atomic result. |

Excluded from measurement are ShaderWall's own process, the shell, DWM and other sessions. Copy and video engines do not trigger on their own. The thresholds are conservative defaults, not values tuned from hardware data. A lightweight or idle game can fall below them; this is a workload detector, not an authoritative game detector.

The optional fullscreen rule, process list and window-coverage rule are ORed with the automatic signals. `--no-pause` disables only the per-monitor foreground coverage rule; `--no-pause-gpu` disables WDDM sampling and Steam recognition.

During global suspension no new wallpaper draw, Present, reload or reattachment occurs. The last frame and resources stay resident, and animation and feedback state survive unless the device is lost. Already-submitted work is not preempted. Benchmarks and explicit previews bypass suspension and keep fixed cadence.

Steam games and demos are recognised separately through installed-path metadata; see [visibility and recognition](VISIBILITY-RECOGNITION.md).

## Per-output GPU budget

`gpu_budget` is measured aggregate GPU timestamp milliseconds per second for one output. Zero disables it; the accepted range is 0–1000. 50 ms/s is a nominal 5% execution duty cycle, not GPU utilisation or a priority reservation.

The configured frame rate is a ceiling. The controller estimates `budget / measured ms per frame`. A costly sample lowers the target rate immediately; the estimate then recovers by at most 10% after eight cheap samples. The minimum rate is 0.25 FPS, and a shader that cannot meet the budget at that floor is simply unsatisfied. The controller cannot preempt a costly draw, and changing cadence changes simulation step timing for feedback shaders.

Samples come from the existing nonblocking D3D11 aggregate timestamp ring. If query creation fails, the configured frame rate is retained with a warning. Reload and recovery reset the controller and reject late samples from the previous shader. Benchmarks ignore the budget.

## Shared adapter budget

`adapter_budget` in the root of the multi profile caps total GPU time per adapter, in milliseconds per second. Zero or absent keeps per-output behaviour; nonzero must be 1–1000.

| Situation | Allocation |
|---|---|
| Two uncapped animated outputs, 50 ms/s | 25 each. |
| One output capped at 10 ms/s | 10 and 40. |
| One output paused or static | The remaining output may use the full cap, subject to its own limit. |

Each adapter has its own cap. Outputs with `gpu_budget=0` participate; other local budgets remain ceilings. Redistribution uses equal-share water filling. Static outputs do not hold an ongoing share, and unused time from a cheap shader is not redistributed until a future demand-aware allocator. Changing the cap or enabling the shared budget requires a restart. The value is a target, not a hard ceiling or a board-power limit.

## Adaptive resolution

`adaptive_resolution=true` lets one output lower and restore its render scale within its configured budget. It requires a positive per-output or shared adapter budget; without one, the editor shows a notice and no adaptation occurs.

- The configured `scale` is the ceiling. The floor is `max(0.1, scale / 2)`.
- Four accepted samples above 115% of budget request a 0.8x linear reduction.
- Sixty samples below 45% request a 1.25x recovery.
- Each successful change starts a five-second cooldown.
- Only animated single-pass shaders participate. SWP graphs and static shaders are excluded.
- After a resize, the prior frame-rate cap is retained while new timing samples recover it. Timing rings and diagnostic aggregates reset so old-resolution samples cannot drive new decisions.
- An allocation failure disables adaptation until a new shader, reattachment or settings change. Turning adaptation off requests restoration of the configured scale.

Adaptive frame rate and adaptive resolution can act at the same time. The editor exposes the toggle under each display's Performance section.

## Benchmarks

Benchmarks are single-output only; `--multi --benchmark` is rejected. Exit the multi controller first and prefer `--no-config` so the workload is explicit.

| Option | Meaning |
|---|---|
| `--benchmark` | Fixed-cadence wallpaper benchmark with repeated phases. |
| `--benchmark-sweep` | Single repeat across the phase set. |
| `--repeat N` | Repetitions, 0–20. |
| `--phase-seconds N` | Phase length, 5–600; default 60. |
| `--warmup N` | Warm-up seconds before measurement. |
| `--output PREFIX` | Output path prefix for reports. |
| `--resident` | Retain the process for repeated benchmark runs; needs at least two warm-up seconds. |
| `--no-telemetry` | Disable optional adapter telemetry in the report. |

Benchmarks bypass render-once, workload suspension, the GPU budget and adaptive resolution. Statistics mode (`--stats`) reflects normal live behaviour instead.

## Validation

`validate_performance.cmd` checks the portable workload and visibility policies, same-session process enumeration using its own executable, negative-coordinate fullscreen geometry, real WDDM PDH samples with exclusion of the current process, sampler cancellation, and aggregate-only offscreen graph timing. It changes no desktop state.

Supervised checks with permission:

1. With `pause_gpu=true`, `pause_fullscreen=false` and an empty `pause_apps`, confirm both outputs suspend during a windowed GPU workload and a background compute workload, then resume after the quiet period.
2. Observe Alt+Tab, lightweight games and idle menus. Record misses and false positives instead of claiming universal recognition.
3. Test a heavy shader against several budgets, then a cheap shader. Measure effective cadence, recovery, static latch, feedback persistence and reload.
4. Test shared budget allocations 25/25 and 10/40, paused and static redistribution, and adaptive scale changes. Record VRAM and GPU timing.

Do not infer zero GPU use, power savings or a hard utilisation cap from zero Present counts.

## References

- [src/performance_policy.h](../src/performance_policy.h)
- [src/workload_policy.h](../src/workload_policy.h)
- [src/resolution_policy.h](../src/resolution_policy.h)
- [src/gpu_timing.h](../src/gpu_timing.h)
- [src/display_controls.h](../src/display_controls.h)
- [src/multi_settings.h](../src/multi_settings.h)
- [docs/VISIBILITY-RECOGNITION.md](VISIBILITY-RECOGNITION.md)
- [validate_performance.cmd](../validate_performance.cmd)

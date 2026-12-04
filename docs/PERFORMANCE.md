# Game-aware pause and adaptive performance (0.9.0 RC1)

## Start here

In the existing v2 multi.ini `[defaults]` section, add or replace:

```ini
pause_fullscreen=true
pause_apps=Game.exe;OtherGame.exe
gpu_budget=50
```

Use executable **basenames** from Task Manager's Details tab. No wildcards or paths;
comparison is case-insensitive, same Windows session only. Empty `pause_apps=` disables
explicit rules. Fullscreen pause is enabled by default, and can be disabled separately.
For a temporary run, `ShaderWall.exe --multi --gpu-budget 50 --pause-apps "Game.exe;OtherGame.exe"`.
Add `--save-settings` to persist the overrides; CLI overrides apply to all output sections.
Edit the current profile rather than recreating it to retain per-display HDR choices.
Both v1 and v2 profiles support the new optional fields; older profiles migrate with
fullscreen enabled, empty executable list, and adaptive budget disabled.

## Pause semantics

* Per-output foreground coverage (`pause` / `--no-pause`) is unchanged.
* Global fullscreen detection combines the documented shell notification state
  (exclusive Direct3D fullscreen, presentation mode, user-not-present) with a visible
  foreground window covering an entire physical monitor. Normal decorated maximized
  windows are excluded from the geometric test. Fullscreen video may intentionally
  trigger the same rule; this is not a reliable universal game classifier.
* `pause_apps` stops **all** wallpaper outputs while a listed executable is alive,
  including windowed and minimized games. Process snapshots are read-only and scoped
  to matching process IDs in the current session; no hooks, injection, game memory
  inspection, GPU process monitoring or elevation. A snapshot failure retains the
  last known match and logs a warning. Only basename identity is checked.
* For multi profiles, fullscreen flags are ORed and executable lists are unioned across
  defaults and all configured sections. A trigger from any section pauses every output.
  Set `pause_fullscreen=false` in defaults and overrides to disable globally, or use
  `--no-pause-fullscreen`. `--no-pause` only disables the preexisting per-output heuristic.
* Window state is sampled at most every 250 ms, executable list at most once a second.
  Resume is debounced by 500 ms from the last observed active state. These are polling
  intervals, not hard realtime latency bounds. No new draw/Present, no reload or
  renderer reattachment while globally paused in the main loops. Initial single-output
  setup can still allocate/compile before the first poll. Pending GPU work is not
  preempted; resources and the last frame remain resident. Topology/device recovery
  may release invalid resources. Windows desktop composition is outside our control.
* Animation time does not advance during the pause, and feedback remains intact unless
  the device/desktop has to be recreated. No catch-up frame burst. Diagnostic logs show
  `Global pause: fullscreen/presentation`, `application-running`, or `none`.
* Benchmark mode deliberately bypasses the new pause policy and budget to preserve the
  validated historical measurement semantics. Explicit `--preview` bypasses global
  pause as well. The screensaver renderer itself is unchanged; the wallpaper can pause
  when the shell reports user-not-present. Secure desktop behavior remains unverified.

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
and real hardware aggregate-only offscreen graph timing/readback. No visible window
or foreground manipulation. `validate_settings` tests temporary profile CLI roundtrip.

With explicit permission only, use existing Dell/Spectrum profile copies and verify:
1. Set a benign process already running as a rule; both rates settle at zero, no reloads;
   remove it from the running process set normally (user closes the process, not agent).
2. A real game fullscreen/borderless and windowed with explicit basename: both pause,
   even after Alt+Tab. Resume after close; no lost DXGI readiness or time jump.
3. A known heavy shader with multiple budgets, then a cheap shader. Verify effective
   cadence, sample counts and GPU cost; test missing/disjoint timestamp handling,
   static latch, feedback persistence and reload. Benchmarks must remain fixed cadence.
4. Keep desktop interaction and power measurements supervised. Do not infer zero
   total GPU use, power savings or a hard utilization cap from zero Present counts.

No adaptive resolution, VRAM eviction or GPU-wide budget allocator in this candidate.

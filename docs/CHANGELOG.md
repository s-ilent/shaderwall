# 0.17.0

- Editor navigation is one tab per display plus General and Library. General holds application, workload, appearance and system diagnostics; display tabs are named from EDID descriptions.
- Live output reconfiguration accepts shader, render scale and HDR changes per output without replacing the host window or other outputs. Failure before the composition commit leaves the current output untouched.
- Immutable weak caches reuse compiled DXBC pixel shaders and encoded SWP image and cubemap assets across outputs; per-output constants, feedback and swapchains remain private.
- Opt-in adaptive resolution adjusts render scale from accepted GPU timing samples, bounded by the configured scale and half of it.
- The library seeds eight bundled wallpapers when empty and generates missing thumbnails one at a time while the dialog is open.
- A shared UI component layer (`ui_layout.h`, `ui_imgui.h`) supplies layout metrics and widgets to the editor and the portable ImGui harness.
- `verify.cmd` adds a reproducible pipeline (`--quick`, `--full`, `--audit`, `--fix-format`) with clang-format and clang-tidy configuration. A missing tool reports UNAVAILABLE and never counts as a pass.
- Version label `0.17.0`; the packer accepts final versions without an `-rc` suffix.
- Static-analysis findings in `render_graph.h` and `performance_win.h` fixed. Formatting normalised across the tree.

# 0.16.0 RC1 (candidate)

- Reference-aligned editor: flat workspace, narrow navigation, fewer borders, smaller scrollbars, page headings and right-aligned profile actions.
- Compact status summary with full details modal; no persistent empty status pane.
- Full-width display profile chooser and labeled controls, dedicated diagnostic metric cards, secondary series, suspended interval tint and chart hover values.
- Actual hidden editor layout fixture for Wallpapers and Diagnostics, plus portable geometry checks. Windows validation pending.

# 0.15.0 RC1 (candidate)

- Structured per-monitor diagnostic snapshots and bounded editor-side histories.
- FPS, target, GPU mean/peak, draw-start interval mean/peak and sampled suspension-state charts.
- Expiring editor heartbeat enables aggregate timing on demand; existing adaptive timing is reused.
- Hidden Windows graph, IPC and offscreen timing tests; Windows validation pending.

# 0.14.0 RC1 (candidate)

- Responsive thumbnail grid with one to six columns, clipped rows, keyboard selection and full-title tooltips.
- Title and SDR/HDR filtering, direct target profile selection and larger selected preview (same bounded render resolution).
- Editor-only 48-slot LRU thumbnail cache, at most four load attempts per frame, negative cache for missing/corrupt images, frame pinning and deferred invalidation.
- Cache released when leaving Library or minimizing editor; no shader execution when browsing.
- Portable gallery tests and hidden Windows draw/cache regressions; Windows validation pending.

# 0.13.0 RC1 (candidate)

- Original semantic palettes, live appearance presets and custom accents with contrast adjustment.
- Independent appearance preferences, compact/comfortable density, DPI-aware UI scale, native import/export.
- Navigation sidebar, narrow-layout selector, scrollable content and fixed profile actions.
- Installed Windows Segoe UI and Consolas fonts (no font redistribution); keyboard-navigable switches.
- Portable theme policy and hidden GUI theme smoke tests; actual Windows editor validation pending.

# 0.12.0 RC1 (candidate)

- Editor-only local library, searchable titles and explicit SDR/HDR selection.
- Native HLSL/DXBC/SWP imports and cancellable offline GLSL/JSON compiler jobs.
- Explicit preview thumbnail capture and cached display.
- Private library and WARP thumbnail regression tests; Windows execution pending.

# 0.11.0 RC1 (candidate)

- Live shader path changes per output, preserving the previous shader on failure.
- Explicit in-editor SDR/HDR previews using the shared renderer, bounded cadence and duration.
- Live profile-scoped diagnostics and retry action.
- Reconstructed Codex RC4 warning fixes and explicit package test cast.
- Windows build and runtime tests pending.

# 0.10.0 RC4 (candidate)

- Correct RC3 false positives: require local Steam appinfo Game/Demo classification before matching installed paths. Missing, malformed, conflicting and non-game records fall back to WDDM.
- Support legacy v39–41 and v42 sharded caches, bounded parsing and synthetic regression fixtures.
- Retain RC3 occlusion unchanged. Real Steam cache and Windows runtime validation pending. RC2 was validated by Codex without source changes (34 steps, offscreen-pass-only, observed dual-output suspension/resume).

# 0.10.0 RC3 (candidate)

- Default automatic workload pause also recognises same-session executables under installed Steam application roots.
- Conservative union-of-windows occlusion for normal rendering, cached across monitors; legacy benchmark coverage unchanged.
- New portable and Windows fixture validators.
- No settings migration or game-specific EXE list required.

# 0.10.0 RC2 (candidate)

- Fullscreen screensaver holds a session-local ownership mutex; wallpaper submission pauses independently of GPU thresholds, fullscreen heuristics or process rules. Preview/configuration do not hold it. Benchmark and wallpaper preview paths intentionally ignore it.
- Optional `adapter_budget` in v2 profile root, allocated across active animated outputs on each adapter, respecting per-output caps. Editor exposes it; changing the adapter cap requires restart. Missing/zero retains previous policy.
- Multi-output housekeeping waits no longer request a high-resolution timer unless the earliest wake is an actual animation deadline.
- Inherits the two `pdh.lib` validator link corrections. Windows execution and real-world workloads are still pending.

# 0.10.0 RC1 (candidate)

- Separate native Dear ImGui Win32/D3D11 settings editor, per-monitor overrides,
  local file picker, bounded standalone preview, workload settings and explicit
  startup/launch controls. No ImGui in resident renderer.
- Explicit commit-pinned dependency acquisition and license-aware packaging.
- Live non-resource profile tuning through a per-session/profile notification;
  structural changes require normal restart.
- Added portable editor policy tests and hidden WARP ImGui readback gate.

# 0.9.0 RC2 (candidate)

- Default automatic per-process WDDM GPU-engine workload suspension on a low-priority sampler thread, independent of window geometry.
- Optional legacy fullscreen and executable rules; no executable list required.
- Portable workload policy and native PDH validation. Thresholds and Windows integration pending hardware validation.

# 0.9.0 RC1 (candidate)

- Global fullscreen and explicit running-application pause, all outputs; separate from per-monitor occlusion.
- Opt-in per-output aggregate GPU-time budget, adaptive FPS only, preserving graph state and static render-once.
- Persistent settings, CLI overrides and portable/native validation. Fixed-cadence benchmarks unchanged. Windows validation pending.

# 0.8.0 RC1 (candidate)

- Rebase onto uploaded 0.6 Git history and restore prior release/saver changes in the new directory layout.
- Conservative compiled-bytecode static detection, per-output render-once latch, continuous benchmark/CLI override and GLSL reflected resolution/time separation.
- Windows validation pending.

# 0.7.0 RC1 (candidate)

- Native Windows screensaver with independent settings, preview and mixed SDR/HDR fullscreen output.
- Shared renderer extracted without logic changes; separate `.scr` process and release packaging.
- Portable policy tests and private preview validator; Windows runtime and supervised gates pending.

# Changelog

## 0.6.1-rc1 — release preparation (candidate)
- Native Windows version resources for both executables, `--version`, and current version in benchmark summaries.
- Updated source-import diagnostics for current graph packaging support.
- Correct preprocessor line-splice order before comment checks; malformed graph inputs rejected.
- Local corpus audit/compile tool; original small compatibility fixtures; WARP bytecode creation probe.
- Existing Strata single-pass audit integrated, no external wallpapers bundled.
- Allowlisted deterministic runtime/import-tools ZIP packaging, SHA-256 manifest, PE checks.
- One noninteractive release gate with isolated settings, clean build, validators and staged ZIP checks.
- User-facing quick start, compatibility matrix and supervised release gate checklist.
- No renderer, scheduler, tray, recovery or benchmark architecture changes.

## 0.6 candidate
Multi-monitor profiles, shared adapter device, independent SDR/HDR outputs, tray and explicit sign-in launcher.

## Earlier
0.5 settings/recovery; 0.4-HDR native scRGB; 0.4 graphs/textures; 0.3 GLSL; 0.2 measurement; 0.1 renderer.
Detailed 0.2–0.6 notes were removed during the 0.17 documentation cleanup.

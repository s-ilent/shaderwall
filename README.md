# ShaderWall 0.16.0 RC1 — Reference-aligned editor

**0.16 RC1:** Flatter workspace, compact profile actions, responsive navigation, dedicated metric cards and unobtrusive status details. Existing diagnostics protocol and resident engine unchanged. See [UI refinement](docs/UI-REFINEMENT.md). Windows visual validation pending.

**0.15 RC1:** Per-monitor two-minute diagnostic graphs, state history and expiring on-demand aggregate GPU timing. See [Diagnostics](docs/DIAGNOSTICS.md). Windows validation pending.

**0.14 RC1:** Responsive, clipped thumbnail grid, lazy bounded cache, SDR/HDR and title filters, profile selection in Library, larger selected preview. No automatic shader execution. See [Wallpaper library](docs/WALLPAPER-LIBRARY.md). Windows GUI validation pending.

**0.13 RC1:** Editor-only semantic theme presets, live appearance changes, Windows light/dark preference, installed Segoe UI/Consolas fonts, density and scaling, navigation sidebar and persistent save/status area. See [Appearance](docs/APPEARANCE.md). Windows GUI validation pending.

**0.12 RC1:** Local searchable library, explicit cached preview thumbnails, cancellable offline import of local shaders and Shadertoy JSON. See [Wallpaper library](docs/WALLPAPER-LIBRARY.md). Windows execution pending.

**0.11 RC1:** Live shader path changes in eligible multi-output sessions, embedded renderer-backed SDR/HDR previews, and profile-scoped diagnostics. See [Settings editor](docs/SETTINGS-EDITOR.md). Codex validated 0.11 at commit `1048451` (34-step gate and dual-output live switching); no product source corrections reported. 0.12 and 0.13 remain candidates.

**Inherited RC4:** Automatic read-only Steam game/demo recognition using local appinfo type metadata (v39–42); unknown and non-game types fall back to GPU workload monitoring. Retains RC3 and cached union-of-windows occlusion. See [Visibility and recognition](docs/VISIBILITY-RECOGNITION.md). Windows validation pending.

**RC2:** Fullscreen ShaderWall screensaver coordination, opt-in per-adapter GPU budget and ordinary waits for non-frame multi-output housekeeping. See [Performance refinement](docs/PERFORMANCE-REFINEMENT.md). Based on the corrected 0.10 RC1 source; Codex reported the RC2 34-step Windows gate and runtime saver-mutex suspension/resume passed without edits.

**New:** separate Dear ImGui settings editor with monitor profiles and live tuning. The 0.9 RC2 vendor-neutral WDDM GPU-workload suspension remains the default; fullscreen/executable rules are optional. Opt-in per-output GPU-time budgets remain available. See [performance settings and validation](docs/PERFORMANCE.md).

Rebased onto uploaded Git commit `1174ded1aa1409576e9e551c3e90af8922e31aea`. Build produces `ShaderWall.exe`, `ShaderWallStartup.exe` and `ShaderWall.scr`, plus `ShaderWallSettings.exe` when the pinned ImGui dependency has been fetched. See [screensaver](docs/SCREENSAVER.md), [static scheduling](docs/STATIC-SHADERS.md), [release gates](docs/RELEASE-GATES.md), [quick start](docs/QUICKSTART.md) and [compatibility](docs/COMPATIBILITY.md). This is a source candidate; Windows validation pending.

## Existing multi-monitor operation

Native C++17 / D3D11 / DirectComposition. Cumulative candidate based on the distributed 0.5 tree plus Codex's reported one-line settings-test BOM fix. See docs/README-0.5.md and earlier READMEs for previous options, shader/package formats, HDR, and benchmark commands. No new mandatory third-party runtime libraries.

## Build and start

Run `build.cmd` in an x64 Visual Studio Native Tools prompt. It builds `ShaderWall.exe`, the small GUI-subsystem `ShaderWallStartup.exe` and `ShaderWall.scr`. Fetch the pinned ImGui sources with `python tools\imgui_dependency.py fetch` before `build.cmd` to also build `ShaderWallSettings.exe`. Keep these and the `shaders` directory together. Keep compiler tooling for source GLSL imports; DXBC and SWP/SWPH deployment do not need it.

```bat
ShaderWall.exe --all --list
ShaderWall.exe --all --seconds 15
ShaderWall.exe --all --save-settings
```

The last command saves `%LOCALAPPDATA%\ShaderWall\multi.ini` and exits. Review that file, setting `hdr=true` only on a monitor whose Windows HDR mode is active. Then run `ShaderWall.exe --multi`. With a saved default multi.ini, running the executable without arguments also selects the multi-output controller. Do not use a global `--hdr` override on a mixed SDR/HDR setup. It applies to every selected profile; non-HDR outputs refuse attachment rather than silently falling back.

### Profile example

Use the actual persistent device-interface paths printed by `--all --list`, not the illustrative values below. The generated profile includes connected, uniquely identifiable monitors. Replace paths/aliases as desired. Blank shader selects the installed mode-specific aurora example. Relative paths resolve from the profile directory. Values are literal UTF-8 key=value; do not quote paths. Lines beginning with `#` are comments.

```ini
version=2
mode=all
[defaults]
shader=
fps=20
scale=0.5
hdr=false
pause=true
recovery=true

[monitor:dell]
device=\\?\DISPLAY#DELL_EXAMPLE
hdr=true

[monitor:spectrum]
device=\\?\DISPLAY#EVE_EXAMPLE
hdr=false
fps=10
scale=0.25
```

`mode=all` uses defaults for newly detected displays without explicit overrides; `mode=independent` only manages named sections. Duplicate mode is simply the same shader assigned to each selected output (separate simulation state). Span is not implemented. Up to 16 retained profiles, including disconnected displays. Ambiguous identities are refused. The monitor identity can change after port/driver changes. A new device with a different identity is a new output in all mode. Defaults are SDR and do not automatically change Windows HDR settings. Section overrides inherit defaults when reading; the serializer writes effective values for each section. Changing defaults in an already-expanded saved file therefore does not replace explicit per-monitor values.

`--multi` imports existing settings.ini (v1) in memory when no multi.ini exists, preserving its single-monitor selection. Save explicitly with `--multi --save-settings` to write v2 without altering v1. `--all --save-settings` explicitly selects all mode; if no v2 profile exists it starts from defaults instead of importing the old pinned selection. For migration plus all mode, save migrated v2 first and then run `--all --save-settings` (a primary alias is dropped in all mode). A supplied `--multi --config FILE` can also read v1, with relative paths interpreted against that file. `--no-config` is for ephemeral runs. `--monitor N` in multi mode restricts to one uniquely identified output. CLI setting overrides apply to all selected sections for that invocation; save only when requested. Compatible editor saves can apply live; structural changes require restart. The tray reload command reloads shader content, not settings.

## Tray

Multi mode creates a native notification icon by default (`--no-tray` disables it). The menu offers pause all, per-monitor pause, reload shaders, retry unavailable monitors, edit saved profile, start at sign-in, exit. Pause/resume does not release the last displayed frame. Manual pause state is session-only. The icon is recreated after TaskbarCreated. No foreground activation except explicitly opening the tray menu/editor. No settings window, browser, service or resident launcher. Menu interaction uses the native modal Windows menu and may briefly interrupt scheduling.

## Sign-in launch (explicit opt-in)

First save and inspect the default multi.ini. Then:

```bat
ShaderWall.exe --install-autostart
ShaderWall.exe --autostart-status
ShaderWall.exe --remove-autostart
```

These manage only the `ShaderWall` value under HKCU\Software\Microsoft\Windows\CurrentVersion\Run. No admin rights needed. Registration requires the launcher and a valid default v2 profile. Tray toggle performs the same explicit operation. The status reports registration, not Windows Startup Apps policy/approval. Moving the installation requires re-registering; remove entry before uninstalling. The launcher starts `ShaderWall.exe --multi --tray --quiet` without a console, using its own directory as CWD, and exits. Quiet mode writes `%LOCALAPPDATA%\ShaderWall\session.log` (replaced on each new quiet session). A per-session named mutex prevents multiple desktop owners; preview is exempt. No entry is installed during compilation or automated tests. To disable an existing entry explicitly, use remove-autostart.

## Implementation and limits

- One device, immediate context and vertex shader per DXGI adapter (matched to attached output), all on a single render thread. Separate composition target, swapchain, pixel shaders, constants, feedback and texture assets per monitor. Pixel shader/asset deduplication and shared rendered-image duplication are deferred.
- Independent deadlines, readiness events, manual pause, foreground-coverage checks and bounded recovery per output. Wait on only due swapchains and message/timer/stop events. No catch-up loop. A slow shader, blocking Present or synchronous reload can still delay another output on the shared thread. The existing coverage heuristic checks the foreground window only, not all covering windows.
- An unavailable pinned output remains in the controller; reconnect can reset retry budget. Other attached outputs continue. Device loss can affect all outputs on that adapter; Explorer restart can affect all host windows. Last-good source/package kept for recovery, feedback and animation reset on recreation. Tray retry explicitly resets failed outputs. No fullscreen fallback or automatic HDR downgrade.
- Separate legacy path for single-output benchmark, stats and preview. `--multi --benchmark` is rejected. For benchmarks select one monitor with legacy arguments, preferably `--no-config` to make the workload explicit; exit the multi controller first. Combined and per-monitor multi-output GPU/power reports are deferred. Multi controller reports aggregate and individual Present calls/s every five seconds in nonquiet mode.
- HDR output remains explicit FP16 scRGB. Physical output, incremental power, actual Explorer recovery and icon interaction remain unverified by existing reports.

## Validation

Portable tests executed here (Clang C++17, -Wall -Wextra -Werror): 42 new profile/startup assertions (also ASan/UBSan), 53 settings/recovery, 5 pacing, 18 metrics, native package and HDR parser/truncation tests using synthetic DXBC fixtures. Python discovery: 57 pass, 6 Windows-only skipped (includes inherited duplicate fixture discovery). No Windows SDK/runtime available; no actual tray, sign-in or multi-monitor rendering validation claimed.

Windows handoff, in an isolated build directory:

1. Preserve 0.5 source and executable. Confirm only the reported BOM fix is needed for its test; this candidate uses `u8"\uFEFF"` in both tests. Build at /W4 and run `validate_settings.cmd`, `validate_glsl.cmd`, `validate_graph.cmd`, `validate_hdr.cmd`, `validate_multi.cmd`. The last uses private hidden HWNDs and no presents to check shared device/context/VS, separate SDR/FP16 swapchains, readiness event selection and cancellation, plus read-only enumeration and autostart status. It does not validate simultaneous visible output.
2. Use temporary v1/v2 profiles with spaces/Unicode and verify print/save/migration, CLI precedence, atomic saves and pinned monitor ambiguity, including all/independent modes. Do not write default profile or HKCU Run value. Verify default profile remains untouched.
3. With explicit user approval, start a bounded two-monitor run using a temporary v2 profile, Dell HDR at 20 FPS/0.5 scale, Spectrum SDR at 10 FPS/0.25 scale. Confirm two separately positioned wallpaper HWNDs below icons, one shared GPU adapter, two distinct swapchains; verify each present rate and no bursts. Check user-observed visuals/clicks/Win+D, per-monitor pause, reload, exit, icon lifecycle, duplicate process rejection and cancellation. Test independent feedback graphs on both outputs and graph/single-pass interleaving; verify no state leakage. Compare ordinary CPU/working set and board power only under suitable controlled conditions.
4. With separate explicit permission, test actual Explorer restart, display disconnect/reconnect and HDR loss/restore. Test tray restoration, no fallback to wrong monitor, no focus theft and no orphan windows. Do not assume hidden-window tests prove this. Autostart registration/removal or sign-in testing requires explicit approval, preserve previous registry value and startup state; no actual sign-out without permission.
5. No desktop capture, topmost probes, foreground manipulation, display setting changes, session locks or startup writes without authorization. Correct concrete defects and return source/logs, not unrelated redesigns. Record /W4 output, hashes, per-output rates, and remaining limitations.

Earlier version documentation, including the per-version READMEs, is in `docs/`.

## Native settings editor

`ShaderWallSettings.exe` is a separate Dear ImGui settings application. Fetch the
pinned build-only dependency explicitly with `python tools\imgui_dependency.py fetch`,
then `build.cmd`. Open the editor directly or via the multi-monitor tray's
**Settings...** item. See [Settings editor](docs/SETTINGS-EDITOR.md) for build,
profile, preview, live tuning and validation details. Scale/HDR/topology
changes require a normal restart; shader paths, FPS and compatible performance tuning can
apply live in an eligible multi-output process. Nothing is written on opening.

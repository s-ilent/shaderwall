# Settings editor

`ShaderWallSettings.exe` is a separate native Win32/D3D11 Dear ImGui process. The wallpaper engine, screensaver and startup launcher do not link ImGui. Opening the editor creates no profile, startup entry or wallpaper; files are written only by an explicit save.

## Build

With Zig 0.17.1, Git and Python on `PATH`:

```
python tools\imgui_dependency.py fetch
build.cmd
```

The fetch pins Dear ImGui 1.92.5 to commit `6d910d5487d11ca567b61c7824b0c78c569d62f0`, copies only the required source blobs and the MIT notice, records SHA-256 hashes and verifies the local manifest before building. The manifest is not a signature against local tampering. `build.cmd` never downloads anything: without the dependency it builds the core binaries only. `build_settings.cmd` fetches the dependency if needed and calls `build.cmd`. The release gate requires it and hashes the dependency sources in its isolated tree.

## Pages

The editor opens with one tab per connected display, plus General, Library and Screensaver. Use `ShaderWallSettings.exe --screensaver` to open directly to the screensaver page.

| Page | Contents |
|---|---|
| General | Launch ShaderWall, open the Screensaver page, open the session log, enable or disable start at sign-in, refresh displays, profile mode and disconnected-profile removal, workload suspension, shared adapter budget, defaults for new displays, appearance, system diagnostics. |
| Display tab | Resolution and runtime state, the wallpaper gallery, preview, frame rate, render scale, Allow HDR, HDR output format, high-precision SDR, pause and recovery, GPU budget, adaptive resolution, and a collapsible diagnostics panel. |
| Library | Local wallpaper collection, import, search, filters and thumbnail capture. See [wallpaper library](WALLPAPER-LIBRARY.md). |
| Screensaver | Shared wallpaper gallery and SDR preview, built-in dim animation, frame rate, render scale, Allow HDR and HDR output format. |

Displays are named from their EDID description. A display with no saved section uses the General defaults in all mode; editing it creates an override tied to its device interface path. Monitor identity is never guessed from enumeration order.

## Profiles

The editor edits the default profile unless launched with `--config PATH`. Single-output TOML version-1 settings can be converted to a version-2 multi-output TOML profile only when explicitly saved as the default multi profile; the old file is not overwritten.

Save validates the selected profile, checks that shader files exist, detects an external edit since load and writes atomically. It is not a concurrent filesystem compare-and-swap. Reload and window close guard unsaved edits. A failed save keeps the window open. The Screensaver page edits `screensaver.toml` independently of the desktop profile; Apply and Reload affect only the selected settings. Closing with unsaved edits in either profile prompts to save both.

## Live changes

A compatible save notifies the running multi-output engine, which independently reloads the profile and checks compatibility.

| Change | Applied |
|---|---|
| Shader path | Queued per output, loaded transactionally. A failed load keeps the previous shader, animation and feedback state. |
| Render scale, Allow HDR, high-precision SDR | Queued as one surface request. Failure before the composition commit leaves the current output untouched. A transient blank frame is possible. |
| Frame rate, per-output GPU budget, pause, recovery, adaptive resolution | Applied to the running output. |
| Monitor sections, section names, shared adapter budget, global workload policy | Require a restart. |

**Allow HDR** is enabled for new profiles and follows the OS mode per display. Disabling it forces SDR. A presentation-only change preserves the shader and graph state when the output dimensions and desktop host are unchanged. A full attachment recovery can still reset animation and feedback. The runtime rechecks display metadata every two seconds.

An accepted save starts a new animation and feedback simulation for a shader change and re-arms static presentation. Invalid replacements retain the known-good source; the saved profile still contains the requested path. Outputs apply independently, so a live update is not an all-monitor atomic commit. Loading is deferred during global pause, manual pause, lock and display-off. Shader compilation remains synchronous on the render thread, so an expensive import can delay other outputs.

Packed 10-bit PQ/Rec.2020 HDR is the default for new or unspecified settings. Use HDR output format in the editor, `packed_hdr=false` in the profile or `--fp16-hdr` for FP16 scRGB. Existing explicit preferences are preserved. Packed PQ falls back to FP16 when unsupported. The preference is included in live surface requests.

## Shader parameters

Native HLSL shaders may declare parameters before their Image code, alongside the existing colour declarations:

```hlsl
// @shaderwall param float flow 0.36 0.05 0.9 "Flow speed"
// @shaderwall param int samples 9 3 12 "Samples"
// @shaderwall param bool glints true "Glints"
// @shaderwall param enum film 0 "Film" "Pure" "Oil" "Soap"
// @shaderwall param color tint 0.1 0.3 0.6 "Tint"
```

The shader uses `swParam_flow`, `swParam_samples`, etc. A colour picker stores sRGB values; the GPU constant is linear Rec.709. Bool is a 32-bit unsigned 0/1. Other parameters use their declared types. There are at most 16 parameters per shader.

An enum is stored as **the option label**, not its ordinal, so reordering the declared options later keeps the author's choice. The GPU still receives a zero-based integer.

### Upgrading saved parameters

A linked bundled wallpaper can change its parameter declarations independently of the profiles that name it, so saved overrides are reconciled against the current schema whenever a display page loads.

| Change | Behaviour |
|---|---|
| Parameter added | Nothing to migrate; the authored default applies |
| Parameter removed | The override is dropped and the repair is reported |
| Range narrowed | The value is clamped into the new range and reported |
| Type changed | Converted where unambiguous (float to int, int to float), otherwise dropped |
| Enum option removed | The label no longer resolves, so the override is dropped |
| Enum option reordered | The label still resolves, so the meaning is preserved |
| Default changed | The explicit override is kept and does not follow the new default |

Repairs happen in the draft, so they appear as an ordinary unsaved change rather than a silent rewrite.

**Legacy limitation.** A profile written before labels were recorded stores an enum as a bare index. An index carries no meaning, so a reordered declaration changes what it selects. Likewise, a profile that predates this rule may omit an override that happened to equal the old default, because such values were not stored, and that parameter now follows the current default. Reconciling cannot recover either fact from the file alone.

Desktop defaults, monitor overrides and the screensaver have independent `parameters` TOML tables. For example `parameters = { flow = 0.4, samples = 6, glints = true, film = 1, tint = [0.1, 0.3, 0.6] }`. Floats must be TOML floating-point values (`1.0`, not `1`); int and enum use integers, colours use a three-component array. Missing keys use shader defaults. A monitor using a different shader does not inherit unrelated parameters; an explicit empty table also clears inherited overrides. A shader selection change in the editor clears that assignment's old parameter values. The CLI `--shader` override clears saved values as well. Old profiles without the field remain readable.

The generated controls stage changes in the selected profile. Preview uses the draft values and updates its constant buffer as controls change. Apply queues a parameter-only update for the running multi-output engine; it keeps the shader, animation time, current render scale and timing state, and rearms static rendering if necessary. Invalid or stale overrides are reported and can be reset explicitly. Combined shader/surface/parameter changes are validated before committing the replacement. Screensaver changes apply on its next launch. Automatic library thumbnails use defaults; the explicit Thumbnail button captures the current preview.

These controls currently support native HLSL only. DXBC and SWP have no parameter metadata carrier yet. Flow speed edits may change phase if the shader multiplies `iTime` directly.

## Cursor interaction

Native HLSL shaders can declare `// @shaderwall cursor` before code. A wallpaper assignment must also enable **Cursor interaction** (`cursor_input = true`, default false) to receive desktop input. This permission follows the monitor assignment, not the shader filename. The controller takes at most one lazy cursor snapshot per active render iteration and maps it to each participating monitor; there are no input hooks, extra threads, or new timer wakeups. Only shaders whose reflected bytecode consumes cursor input allocate/bind the buffer and request sampling. Cursor coordinates are bottom-left render-space pixels, adjusted for render scale and monitor origin. `iCursorValid` is 1 only on the owning monitor, and `iCursorButtons` uses physical left/right/middle bits 1/2/4. An invalid pointer is all zero. The shader can read mouse position and current buttons even when a different application has focus if the wallpaper is rendering; this is why permission is explicit.

The editor preview instead uses the hovered image rectangle and ImGui's local mouse state. Standalone `--preview` uses only its foreground client area. Automatic thumbnails, benchmarks and the screensaver (including its preview) have neutral input. Cursor-dependent shaders remain conservatively continuous even when permission is disabled, but use no OS pointer sampling in that case. Suspended outputs do not sample input. Cursor position is not persisted or logged. Cursor states represent snapshots, not events or history; the renderer does not simulate mouse ripples itself.

Oil Slick, Newton, Fire, Plasma, Biolume and Ferro now expose flow, exposure, dispersion, scale, film, medium, spectral sample count and cursor strength. Default values preserve the original Subtle preset and a neutral cursor reproduces the original idle shader. Existing imported library copies are not rewritten automatically; reimport the bundled HLSL from the new version to access its parameters. The six exact legacy HLSL titles with the `SPECTRA: ` prefix are displayed without that prefix, without changing the stored titles or paths. The older four caustics remain independent legacy shaders. See [SPECTRA presets](SPECTRA-PRESETS.md).

## Shader presets

Configurable native HLSL wallpapers can declare named presets in their header. Selecting a preset replaces parameter overrides with the preset values relative to shader defaults, updates the selected preview, and stages the assignment for Apply. Saved profiles contain the actual values, not the preset name. A manual edit changes the selection indicator if the values no longer match. Existing imported copies must be reimported to acquire updated source declarations.

## Configurable GLSL packages

Import configurable GLSL or Shadertoy JSON through the wallpaper library. The offline packer retains the Image's parameters, presets and cursor declaration in SWP8. The same controls apply to every pass; cursor coordinates use each pass's resolution. Applying parameter changes preserves feedback history and animation time. Direct GLSL-to-DXBC compilation remains metadata-free; use the package path for configurable shaders.

## Preview

Preview is explicit, uses the product renderer and graph implementation, and renders to a 320 x 180 application-owned target at most five times per second for 15 seconds. A static shader is drawn once and retained. Animated previews keep their final image. All previews render directly to the virtual SDR target; the generated shader wrapper maps HDR-authored colour to SDR using the common display transform. No shader executes merely by selecting it.

## Validation

`validate_editor.cmd` runs the editor model, library, theme, gallery, diagnostic, layout and UI component tests, then a real ImGui Win32/DX11 draw and readback on WARP. It also runs `ShaderWallSettings.exe --self-test-import` against the real GLSL and graph fixtures, including a rejected missing asset map. No user profile or registry value is changed.

Supervised checks: open from the tray, one tab per display, edit and save temporary profiles, reject an external edit, confirm live shader and scale changes, confirm structural changes are refused, preview SDR and HDR shaders, resize across mixed-DPI displays, and close with unsaved changes.

## References

- [src/settings_editor.cpp](../src/settings_editor.cpp)
- [src/editor_model.h](../src/editor_model.h)
- [src/display_controls.h](../src/display_controls.h)
- [src/embedded_preview.h](../src/embedded_preview.h)
- [tools/imgui_dependency.py](../tools/imgui_dependency.py)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/DIAGNOSTICS.md](DIAGNOSTICS.md)
- [docs/APPEARANCE.md](APPEARANCE.md)
- [docs/WALLPAPER-LIBRARY.md](WALLPAPER-LIBRARY.md)
- [docs/LIVE-OUTPUT.md](LIVE-OUTPUT.md)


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

The editor opens with one tab per connected display, plus General and Library.

| Page | Contents |
|---|---|
| General | Launch ShaderWall, open the screensaver dialog, open the session log, enable or disable start at sign-in, refresh displays, profile mode and disconnected-profile removal, workload suspension, shared adapter budget, defaults for new displays, appearance, system diagnostics. |
| Display tab | Resolution and runtime state, the wallpaper gallery, preview, frame rate, render scale, Allow HDR, high-precision SDR, pause and recovery, GPU budget, adaptive resolution, and a collapsible diagnostics panel. |
| Library | Local wallpaper collection, import, search, filters and thumbnail capture. See [wallpaper library](WALLPAPER-LIBRARY.md). |

Displays are named from their EDID description. A display with no saved section uses the General defaults in all mode; editing it creates an override tied to its device interface path. Monitor identity is never guessed from enumeration order.

## Profiles

The editor edits the default profile unless launched with `--config PATH`. Single-output TOML version-1 settings can be converted to a version-2 multi-output TOML profile only when explicitly saved as the default multi profile; the old file is not overwritten.

Save validates the complete profile, checks that shader files exist, detects an external edit since load and writes atomically. It is not a concurrent filesystem compare-and-swap. Reload and window close guard unsaved edits. A failed save keeps the window open.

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

An optional profile-only `packed_hdr=true` preference (also `--packed-hdr`) requests opaque packed PQ HDR rather than FP16. It is included in the live surface request. It is experimental and has no dedicated editor control yet; the default remains FP16.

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


# Settings editor (0.10.0 RC1)

ShaderWallSettings.exe is a separate native Win32/D3D11 Dear ImGui process.
The wallpaper engine, screensaver and startup launcher do not link ImGui.
It creates no config files, startup entries or wallpapers just by opening.

## Build

In an x64 MSVC tools prompt, with Git and Python installed:

```
python tools\imgui_dependency.py fetch
build.cmd
```

The explicit fetch pins Dear ImGui 1.92.5 to
`6d910d5487d11ca567b61c7824b0c78c569d62f0`. It copies only the required source
blobs and MIT notice from that commit, records SHA-256 hashes, and verifies
against that local manifest before building. The manifest is not an independent
signature or proof against malicious local tampering. No implicit downloads in
build.cmd. Without the dependency, build.cmd builds only the existing core;
`build_settings.cmd` requires the dependency. The full release gate requires it
and copies and hashes the dependency sources in the isolated build tree.
The binary ZIP includes the actual upstream notice.

## Use

Launch ShaderWallSettings.exe, or choose Settings... from the multi-output
engine's tray. Use the default profile or `--config PATH` to edit another.
Select a connected display and Add override; existing saved displays (including
disconnected displays) are editable. Defaults apply to unconfigured displays
in all mode. Existing version-1 settings are migrated only when explicitly saved
as the default multi profile; the old file is not overwritten. A migrated
primary-only profile can be pinned to the current physical primary before
switching to all mode. Monitor IDs are never guessed from index alone.

Browse local HLSL, GLSL, single-pass JSON, DXBC or SWP. Multipass JSON requires
prior packing using the existing tools. Preview is an explicit bounded 15-second
request using the existing standalone preview process (10 FPS, 0.5 scale,
selected monitor). No capture; GLSL preparation can take longer than the preview
runtime. No thumbnails or online catalogue in this candidate. The UI does not
compile/execute arbitrary shaders just by selecting them. Unicode paths are
preserved; the bundled default ImGui font may not display all glyphs.

Save validates profile structure and file existence, checks for an external
edit since load, and uses the existing atomic write. This is not a concurrent
filesystem compare-and-swap. Reload and closing guard unsaved edits. Startup
registration is changed only by explicit enable/disable buttons for the default
profile. Launch is explicit and refuses a known running desktop engine; no
forced exit or process termination. Screen saver config opens its native dialog.

## Live changes

The editor sends a local, per-profile notification after a compatible save.
The eligible multi-output engine (no CLI profile overrides, --all, monitor
selection, bounded run or --no-config) independently reads the profile and checks
compatibility. FPS, existing positive GPU budget value, coverage pause and
recovery flags can change without recreating renderers, losing simulation state
or rearming static shaders. A budget enable/disable, global workload policy,
resolution, HDR, shader path, monitor section or mode change requires exiting the
engine normally and relaunching. No forced restart. The UI reports a request,
not success; check the session log for acknowledgement. If a structural save
has not been applied, later tuning requests remain rejected by the running engine.
Single-output CLI mode is not a live editor target. Existing benchmarks are
unchanged. Engine validates its own saved profile; notifications contain no
executable commands or profile payload. Only the local session is addressed.

## Validation

`validate_editor.cmd` builds the portable model tests and runs a private hidden
WARP window with the actual ImGui Win32 and DX11 backends. It checks draw vertices
and reads back its own render target, not the desktop. No user profile or registry
changes. Full `validate_release.cmd NEW_DIR` includes this test and checks the
extracted editor executable again. Actual GUI interactions, real HDR previews,
DPI and resize across monitors, runtime live profile acknowledgement and startup
registration must be tested separately with permission.

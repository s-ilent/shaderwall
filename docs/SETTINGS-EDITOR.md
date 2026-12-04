# Settings editor (0.11.0 RC1)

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
prior packing using the existing tools. Preview is an explicit in-editor, 320 x 180 application-owned render target using
ShaderWall's renderer and graph implementation. It submits at most five frames
per second, retains static output after one draw, and stops after 15 seconds
of elapsed time. Animated previews retain their final image; switching tabs,
minimizing or closing the preview releases it. HDR previews render to FP16 and
use an SDR Reinhard mapping followed by sRGB encoding (negative RGB clipped
for display only). This is not a physical HDR or wide-gamut preview. GLSL
compilation is synchronous on explicit preview request and can take time;
no shader executes just by selecting it. Very expensive shaders can still
stall the GPU, and package assets retain normal graph memory limits. The local thumbnail library is described in [Wallpaper library](WALLPAPER-LIBRARY.md); no online catalogue. Unicode paths are preserved; installed Windows fonts and the ImGui fallback may not display all glyphs.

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
or rearming static shaders when only those tuning settings change. Shader path
changes are queued per output and loaded transactionally into the existing
renderer. A successful shader switch starts a new animation and feedback
simulation, and rearms static presentation. An invalid replacement keeps the
old shader, animation, feedback and recovery source. The saved profile still
contains the requested path; fix or revert it before restarting, or retry
using the Diagnostics tab. Separate outputs can independently succeed or fail;
this is not an all-monitor atomic commit. Disconnected outputs apply queued
changes after reattachment; an output with no prior valid shader can retry
attachment using the new path. Loading is deferred during global pause,
manual pause, lock or display-off. Shader compilation remains synchronous on
the renderer thread (as with hot reload); expensive imports can delay other
outputs. HDR mode, resolution, budget enable/disable, global workload policy,
adapter budget, monitor sections and topology remain restart-required.
No forced restart. If a structural save has not been applied, subsequent
requests with that structural change remain rejected by the running engine.
Single-output CLI mode is not a live editor target. Existing benchmarks are
unchanged. Engine validates its own saved profile; notifications contain no
executable commands or profile payload. Only the local session is addressed.

## Live diagnostics

The Diagnostics tab reads a local profile-scoped shared-memory snapshot once
per second. The engine publishes once per second and never waits for a reader.
Snapshots expire after five seconds; a missing/stale snapshot does not mean
an engine is necessarily stopped. Only eligible multi-output sessions publish.
The transport uses a named mutex with zero-timeout acquisition, a versioned
bounded mapping, and the existing profile name hash. No profile data is written
to disk by diagnostics, no new worker thread, no additional GPU timestamp
queries. Existing adaptive samples provide a smoothed execution estimate; when
adaptive timing is disabled or unsampled, GPU timing is explicitly unavailable.
Presents/s is the number of Present calls that returned without error in the
last interval, not display refresh rate. State, pause reasons, configured and
effective FPS, active path, render resolution, mode and switch acknowledgement
are shown. There is no board power or GPU utilization percentage here. Global
state is sampled during each scheduler iteration. Save acknowledgement is
reported by the running engine, not inferred from a successful file save.

## Validation

`validate_editor.cmd` builds the portable model tests and runs a private hidden
WARP window with the actual ImGui Win32 and DX11 backends. It checks draw vertices
and reads back its own render target, not the desktop. The hidden test also
checks SDR and tone-mapped HDR preview pixels, valid/invalid shader replacement,
and the bounded diagnostics mapping lifecycle. The multi-output hidden test
checks output path and last-good source commits and feedback-clock reset policy. No user profile or registry
changes. Full `validate_release.cmd NEW_DIR` includes this test and checks the
extracted editor executable again. Actual GUI interactions, real HDR previews,
DPI and resize across monitors, runtime live profile acknowledgement and startup
registration must be tested separately with permission.

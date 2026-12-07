# ShaderWall

ShaderWall draws shader wallpapers on the Windows desktop, behind the icons. Each monitor has its own shader, frame rate, render scale and SDR or HDR output. Native C++23 on D3D11 and DirectComposition. No browser, service or framework.

## Status

- Source release. No installer, updater, code signing or telemetry upload.
- `verify --full` builds the binaries, runs nine offscreen validators, the Python suites and the packaging checks. Offscreen only; it proves nothing visual.
- Supervised checks outstanding: tray, sign-in launch, mixed HDR/SDR, Explorer restart, sleep, lock. See `docs/RELEASE-GATES.md`.
- Licensed under GPL-3.0-only. See [LICENSE](LICENSE).

## Capabilities

| Area | Behaviour |
|---|---|
| Outputs | One composition surface per monitor, with independent shader, frame rate (1–60), render scale (0.1–1) and SDR or HDR output (packed PQ by default, FP16 scRGB selectable). A profile holds up to 16 monitor sections. |
| Shaders | HLSL source, compiled DXBC, SWP/SWPH packages, GLSL through the offline compiler, and Shadertoy JSON through the packer with a local asset map. |
| Graphs | Multi-pass graphs with buffers and feedback. Texture and cubemap inputs are WIC-decoded assets declared in the package. |
| Static shaders | Shaders whose reflected constants exclude time and frame are drawn once and the composed frame is retained. |
| Workload pause | Automatic suspension from WDDM GPU engine load and from recognised Steam games and demos; optional fullscreen rule, process list and window-coverage rule. |
| Adaptive resolution | Opt-in per output and requires an active GPU budget. Render scale moves between the configured value and half of it. |
| Screensaver | `ShaderWall.scr`, with independent settings and `/c`, `/p` and `/s` modes. |
| Settings editor | `ShaderWallSettings.exe` with General, one tab per display, Library and Screensaver tabs; previews, diagnostics, appearance and live tuning. |
| Library | Links bundled wallpapers described by the shipped `defaults.toml`, and imports local shaders with titles, SDR/HDR mode and optional thumbnails. |
| Tray and sign-in | Tray pause, reload, retry, edit and exit. An optional HKCU Run entry starts `ShaderWallStartup.exe`, which launches `ShaderWall.exe`. |

## Requirements

| Component | Requirement |
|---|---|
| Runtime | 64-bit Windows 10 or later. Validated on Windows 11. Windows 10 untested. |
| GPU | A Direct3D 11 adapter that supports shader model 5.0. |
| Build | Zig 0.17.1 on `PATH`. The build targets `x86_64-windows-gnu` and needs no Visual Studio or Windows SDK. |
| Verification | Visual Studio with a C++23-capable MSVC toolchain and LLVM 23.1.5 for the syntax and clang-tidy stages. The language baseline and the toolchain capability results are in [docs/CODE-QUALITY.md](docs/CODE-QUALITY.md). |
| Tooling | Python 3.11 or later for the verification pipeline and compiler tools. Git to fetch the pinned Dear ImGui dependency for the settings editor. |
| Shader import | Python, glslangValidator and SPIRV-Cross on `PATH` for GLSL and Shadertoy JSON. HLSL compiles through the shipped `d3dcompiler_47.dll`; no fxc or Windows SDK is required. |

## Build

1. Install Zig 0.17.1 and put `zig` on `PATH`.
2. Change to the repository root.
3. Optional, for the settings editor: run `python tools\imgui_dependency.py fetch`. This needs Git and network access and pins Dear ImGui 1.92.5.
4. Run `build.cmd`.

The build writes into `build\bin`: `ShaderWall.exe`, `ShaderWallStartup.exe` and `ShaderWall.scr`, plus `ShaderWallSettings.exe` when the ImGui dependency is present. `build.cmd` installs `shaders` and `fixtures` beside them, so `build\bin` runs directly. Package a portable tree with:

```bat
python tools\stage.py --variant runtime
```

This writes `dist\ShaderWall-<version>-win-x64\`. Use `--variant import` to add the offline compiler tools and the GLSL/JSON shader sources.

## First run

1. Stage a portable tree with `python tools\stage.py --variant runtime`.
2. Change to `dist\ShaderWall-<version>-win-x64`.
3. Run `ShaderWall.exe --all --list`. Each connected display is printed with its index, name, resolution and `device=` path.
4. Run `ShaderWall.exe --all --save-settings`. This writes `%LOCALAPPDATA%\ShaderWall\multi.toml` and exits.
5. Edit the profile. The default `hdr=true` follows Windows HDR on each monitor; set `hdr=false` to force SDR. Use the `device=` paths printed in step 3.
6. Run `ShaderWall.exe --multi`. With a saved default profile, `ShaderWall.exe` without arguments selects the same controller.

A profile is a UTF-8 TOML document. Quote strings; single quotes preserve literal Windows backslashes. `#` introduces a comment outside strings. This excerpt shows the shape written by `--all --save-settings`:

```toml
version = 2
mode = 'all'

[defaults]
shader = ''
fps = 20
scale = 0.5
hdr = false
adaptive_resolution = false
pause = true
recovery = true
pause_fullscreen = false
pause_gpu = true
pause_apps = []
gpu_budget = 0

[[monitors]]
name = "dell"
device = '\\?\DISPLAY#DEL_EXAMPLE'
hdr = true
```

An empty `shader` selects the default named by the shipped `defaults.toml` for the output mode; `shader = 'bundled:aurora'` follows a bundled shader update without pinning an install path. Relative paths resolve from the profile directory. `mode=all` applies `[defaults]` to newly detected displays and uses the ordered `[[monitors]]` entries as overrides; `mode=independent` manages only those entries. `--hdr` allows HDR on each selected output when Windows HDR is active.

Run `ShaderWall.exe --help` for the single-output command line, including bounded runs, preview, listing, statistics and benchmarks. `--multi --benchmark` is rejected; benchmark one monitor through the single-output path after exiting the multi controller.

## Settings editor

`ShaderWallSettings.exe` is a separate Win32/D3D11 Dear ImGui process. It opens the default profile, or another profile through `--config PATH`, and creates no files, startup entries or wallpapers merely by opening. Opening it from the tray uses the running engine's profile.

- **General** holds launch, screensaver configuration, session log, sign-in registration, profile mode, workload suspension, shared adapter budget, defaults for new displays, appearance and system diagnostics.
- **Each display tab** stages a shader from the library or a file, and edits frame rate, render scale, HDR, pause and recovery, GPU budget and adaptive resolution. Preview is explicit and bounded to 320 x 180.
- **Library** manages imported wallpapers and captures preview thumbnails.
- **Screensaver** edits the independent screensaver profile with the same library, preview and display controls.

A compatible save can apply live to a running multi-output engine: shader path, render scale, HDR mode, per-output budget, frame rate, pause and recovery. Topology, the shared adapter budget, global workload policy and monitor sections still require a restart. Nothing is written by opening the editor; use **Save profile** to persist.

## Screensaver

`ShaderWall.scr` is a standalone screensaver with settings in `%LOCALAPPDATA%\ShaderWall\screensaver.toml`. Right-click the file and choose **Install**, or select it in Windows Screen Saver Settings. It accepts `/c` for configuration, `/p HWND` for the preview protocol and `/s` for fullscreen across the active monitors. The default is an embedded moving shader; custom inputs are restricted to `.hlsl`, `.dxbc` and `.swp`. The fullscreen saver holds a session-local mutex that suspends wallpaper drawing for its lifetime.

## Verification

| Command | Scope |
|---|---|
| `verify.cmd --quick` | Git hygiene, formatting, syntax through the real MSVC environment and clang-tidy over `src`. |
| `verify.cmd --full` | The quick stages plus the build, nine validators and the release gate. |
| `verify.cmd --audit` | Cppcheck, MSVC `/analyze` and an ASan capability probe. |
| `verify.cmd --fix-format` | Applies clang-format in place; whitespace only. |

Every stage reports PASS, FAIL, SKIP or UNAVAILABLE, and a missing tool never counts as a pass. The release gate runs offscreen: it creates no visible wallpaper windows, captures no desktop and changes no display settings. Visual behaviour, tray interaction and shell recovery need a supervised run.

## Limits

- Spanning one image across monitors is not implemented. Each output is independent.
- Windows HDR mode is never changed. An HDR request on a monitor without HDR active is refused.
- Outputs on one adapter share a device, immediate context and render thread. A slow shader, blocking Present or synchronous reload can delay another output.
- An unavailable output stays in the controller for reconnection. Device loss affects every output on that adapter, and an Explorer restart affects every host window.
- Static scheduling and adaptive resolution are heuristics with the exclusions documented in their pages. Feedback state resets when a graph is rebuilt or the shader changes.
- Imported library entries are immutable and are not watched for external edits. GLSL and JSON import requires the external compilers on `PATH`; the import-tools package ships scripts only.

## Licence

ShaderWall is licensed under the GNU General Public License, version 3 only (GPL-3.0-only). The full text is in [LICENSE](LICENSE).

Copyright (C) 2026 s-ilent.

The settings editor uses Dear ImGui, which is licensed under the MIT Licence. Its notice is in `ShaderWallSettings-ImGui-LICENSE.txt` and is included in distribution packages.

## References

| Source | Use |
|---|---|
| [docs/QUICKSTART.md](docs/QUICKSTART.md) | Short installation and first-run path. |
| [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) | Supported platforms, shader formats and corpus tools. |
| [docs/RELEASE-GATES.md](docs/RELEASE-GATES.md) | Automated gate, supervised gates and distribution readiness. |
| [docs/CHANGELOG.md](docs/CHANGELOG.md) | Version history. |
| [docs/SCREENSAVER.md](docs/SCREENSAVER.md) | Screensaver modes, settings and limits. |
| [docs/STATIC-SHADERS.md](docs/STATIC-SHADERS.md) | Static detection and render-once scheduling. |
| [docs/PERFORMANCE.md](docs/PERFORMANCE.md) | Workload suspension, GPU budgets, adaptive resolution and benchmarks. |
| [docs/SETTINGS-EDITOR.md](docs/SETTINGS-EDITOR.md) | Editor pages, preview, live tuning and diagnostics. |
| [docs/DIAGNOSTICS.md](docs/DIAGNOSTICS.md) | Per-output histories and the diagnostic transport. |
| [docs/WALLPAPER-LIBRARY.md](docs/WALLPAPER-LIBRARY.md) | Library storage, imports and thumbnails. |
| [docs/APPEARANCE.md](docs/APPEARANCE.md) | Themes, density, UI scale and appearance files. |
| [docs/VISIBILITY-RECOGNITION.md](docs/VISIBILITY-RECOGNITION.md) | Steam recognition and multi-window coverage. |
| [docs/LIVE-OUTPUT.md](docs/LIVE-OUTPUT.md) | Live reconfiguration, shared immutable resources and adaptive resolution. |
| [docs/UI-COMPONENTS.md](docs/UI-COMPONENTS.md) | Editor component layer and layout contract. |
| [docs/CODE-QUALITY.md](docs/CODE-QUALITY.md) | Verification tools, configuration and static analysis results. |
| [src/version.h](src/version.h) | Version labels and icon resource ids. |
| [build.cmd](build.cmd) | Core build and output list. |
| [verify.cmd](verify.cmd) | Verification entry point. |
| [tools/release_gate.py](tools/release_gate.py) | Offscreen release gate steps. |
| [tools/release_pack.py](tools/release_pack.py) | Distribution packaging and checks. |
| [src/settings.h](src/settings.h) | Settings fields, defaults and limits. |
| [src/multi_settings.h](src/multi_settings.h) | Profile format and monitor-section limits. |
| [src/display_controls.h](src/display_controls.h) | Per-display controls exposed by the editor. |
| [LICENSE](LICENSE) | GNU General Public License version 3. |



# Quick start

ShaderWall draws animated shader wallpapers on the Windows desktop. This page is the shortest path from a source checkout to a running wallpaper.

## Requirements

- 64-bit Windows 10 or later, with a Direct3D 11 adapter that supports shader model 5.0.
- Zig 0.17.1 on `PATH`. The build needs no Visual Studio or Windows SDK.
- Visual Studio 2022 and LLVM 23.1.5 only for the full verification stages.
- Python 3.11 or later for the verification pipeline and shader import tools.
- GNU gettext (`msgfmt`) for the build: `build.cmd` compiles the catalogues `locales/LINGUAS` lists and stages them beside the products. An install without them can only run in English.
- Git only if you want the settings editor, whose pinned Dear ImGui dependency is fetched through Git.

## Build

1. Open a terminal in the repository root with `zig` on `PATH`.
2. Optional: `python tools\imgui_dependency.py fetch` to prepare the settings editor build.
3. `build.cmd`.

The build writes into `build\bin`: `ShaderWall.exe`, `ShaderWallStartup.exe`, `ShaderWall.scr` and, with the dependency present, `ShaderWallSettings.exe`. `build.cmd` installs `shaders`, `fixtures` and the compiled `locales` beside them, so `build\bin` runs directly.

Stage a portable tree with `python tools\stage.py --variant runtime`. This writes `dist\ShaderWall-<version>-win-x64\`.

## First wallpaper

1. Change to `dist\ShaderWall-<version>-win-x64`.
2. Run `ShaderWall.exe --all --list`. Note the `device=` path printed for each display.
3. Run `ShaderWall.exe --all --save-settings`. This writes `%LOCALAPPDATA%\ShaderWall\multi.toml` and exits.
4. Open the profile and set each monitor's `device`, `shader`, `fps`, `scale` and `hdr` values. The default `hdr=true` follows Windows HDR on each monitor; set `hdr=false` to force SDR. `--hdr` allows HDR when active; `--sdr` forces SDR.
5. Run `ShaderWall.exe --multi`.

For high-precision SDR presentation, set `high_precision_sdr=true` on the desired output or use `--high-precision-sdr`. Advanced Color SDR/WCG uses FP16 linear; conventional SDR uses packed 10-bit. This is ignored while HDR presentation is active; use `--standard-sdr` to restore the 8-bit SDR path.

For an experimental opaque 10-bit HDR swapchain, use `--packed-hdr` (or `packed_hdr=true` in a display profile). ShaderWall uses PQ/Rec.2020 only when HDR is active and falls back to FP16 if DXGI rejects the format or colour-space tag. Use `--fp16-hdr` to restore the default. Previews ignore this preference.

A bounded run is the safer first test: `ShaderWall.exe --all --seconds 15` exits on its own. Pressing Escape closes a `--preview` window, which always presents in SDR.

With a saved default profile, `ShaderWall.exe` without arguments starts the multi-output controller. `ShaderWall.exe --help` lists the single-output options, including benchmarks and diagnostics.

## Settings editor

Run `ShaderWallSettings.exe`, or choose Settings from the tray menu. The editor opens the default profile unless `--config PATH` names another. General holds application and workload settings; each display tab stages a shader and edits its output settings; Library manages imported wallpapers. Nothing is written until an explicit save.

## Screensaver

Right-click `ShaderWall.scr` and choose Install, then select it in Windows Screen Saver Settings. The command line accepts `/c` for configuration, `/p HWND` for the preview protocol and `/s` for fullscreen across active monitors.

## Next

| Page | Contents |
|---|---|
| [README](../README.md) | Project overview, status and limits. |
| [Compatibility](COMPATIBILITY.md) | Platforms, shader formats and corpus tools. |
| [Settings editor](SETTINGS-EDITOR.md) | Editor pages, preview, live tuning and diagnostics. |
| [Release gates](RELEASE-GATES.md) | Automated and supervised validation. |

## References

- [README.md](../README.md)
- [build.cmd](../build.cmd)
- [docs/COMPATIBILITY.md](COMPATIBILITY.md)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)
- [docs/RELEASE-GATES.md](RELEASE-GATES.md)

Configuration files now use TOML. Recreate old INI profiles in the editor or with `--save-settings`; the old files are not deleted. `--print-settings` emits TOML. Quote text values and use `[[monitors]]` entries with `name` and `device`.



# Quick start

ShaderWall draws animated shader wallpapers on the Windows desktop. This page is the shortest path from a source checkout to a running wallpaper.

## Requirements

- 64-bit Windows 10 or later, with a Direct3D 11 adapter that supports shader model 5.0.
- Visual Studio 2022 with the Desktop development with C++ workload and a Windows SDK.
- Python 3.11 or later for the verification pipeline and shader import tools.
- Git only if you want the settings editor, whose pinned Dear ImGui dependency is fetched through Git.

## Build

1. Open an x64 Native Tools Command Prompt for VS 2022 in the repository root.
2. Optional: `python tools\imgui_dependency.py fetch` to prepare the settings editor build.
3. `build.cmd`.

The build writes into `build\bin`: `ShaderWall.exe`, `ShaderWallStartup.exe`, `ShaderWall.scr` and, with the dependency present, `ShaderWallSettings.exe`. `build.cmd` copies `shaders` and `fixtures` beside them, so `build\bin` runs directly.

Stage a portable tree with `python tools\stage.py --variant runtime`. This writes `dist\ShaderWall-<version>-win-x64\`.

## First wallpaper

1. Change to `dist\ShaderWall-<version>-win-x64`.
2. Run `ShaderWall.exe --all --list`. Note the `device=` path printed for each display.
3. Run `ShaderWall.exe --all --save-settings`. This writes `%LOCALAPPDATA%\ShaderWall\multi.ini` and exits.
4. Open the profile and set each monitor's `device`, `shader`, `fps`, `scale` and `hdr` values. Set `hdr=true` only on a monitor whose Windows HDR mode is active.
5. Run `ShaderWall.exe --multi`.

A bounded run is the safer first test: `ShaderWall.exe --all --seconds 15` exits on its own. Pressing Escape closes a `--preview` window.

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

# Developing ShaderWall

## Build and verify

Use Zig 0.17.1 and Python 3.11 or later on `PATH`. Visual Studio and LLVM are needed only for the verification stages. Fetch the pinned build-only Dear ImGui dependency explicitly before building the settings application:

```bat
python tools\imgui_dependency.py fetch
build.cmd
verify.cmd --quick
verify.cmd --full
```

Without ImGui, the build produces only the renderer, startup launcher and screensaver. The full verification/release gate requires the dependency and glslangValidator and SPIRV-Cross. HLSL compiles through `ShaderWallCompile.exe` and the pinned `d3dcompiler_47.dll`, so no fxc or Windows SDK is required. See [code quality](CODE-QUALITY.md) and [release gates](RELEASE-GATES.md). Keep generated artifacts out of Git. Follow `AGENTS.md` for verification and formatting conventions.

## Build layout

| Path | Contents |
|---|---|
| `.zig-cache` | Compiler cache and intermediates. |
| `build\bin` | Executables, the ImGui notice, and copies of `shaders` and `fixtures` so the directory runs directly. |
| `build\validation` | Test executables and generated fixtures. |
| `dist\ShaderWall-<version>-win-x64` | Staged portable tree; add `-import` for the compiler-tool variant. |

`build.cmd` writes the products under `build` and then stages them into `%LOCALAPPDATA%\ShaderWall\app`, replacing the copy already there so a single install stays current. Validation must not touch an installed application, so `build.cmd --build-only` stops after `build\bin` and every `validate_*.cmd` uses it. `SHADERWALL_NO_INSTALL=1` has the same effect, and the release gate sets it because the gate builds and packages into its own tree. `build\validation` holds the test executables compiled by `zig build`. Stage a portable tree with `python tools\stage.py --variant runtime` or `--variant import`, then package it with `tools\release_pack.py create --stage <tree> --out <zip>`. `clean.cmd` removes `build`, `dist`, `.zig-cache` and the legacy `validation` directory.

For automated validation, use private off-screen targets and explicit isolated profiles. Do not capture the desktop, change display settings, register startup, restart Explorer or manipulate focus without separate approval. A clean release gate is an off-screen result, not approval to publish.

## Current documentation

The root README and the following guides are the supported user-facing documentation shipped with new distributions:

- [Quick start](QUICKSTART.md)
- [Settings editor and live profiles](SETTINGS-EDITOR.md)
- [Wallpaper library](WALLPAPER-LIBRARY.md)
- [Shader compatibility and authoring](COMPATIBILITY.md)
- [Screensaver](SCREENSAVER.md)

The implementation notes in `docs/` remain source-only. For specific subsystems, see [UI components](UI-COMPONENTS.md), [diagnostics](DIAGNOSTICS.md), [appearance](APPEARANCE.md), [live output and resources](LIVE-OUTPUT.md), [performance](PERFORMANCE.md), [visibility](VISIBILITY-RECOGNITION.md), and [static scheduling](STATIC-SHADERS.md).

The settings editor's reusable components live in `src/ui/`. That directory may include only its own headers, Dear ImGui and the standard library; `verify --quick` enforces it with the `ui-boundary` stage.

## Historical records

`CHANGELOG.md` is the maintained version history. The earlier per-version READMEs and baseline, maintenance and UI-refinement notes were removed during the 0.17 documentation cleanup.

The statically compiled toml++ 3.4.0 header and MIT notice are vendored; builds do not fetch it. The source checkout also contains `docs/CONFIGURATION.md`.

The gettext runtime `dp_intl` is vendored under `third_party/dp_intl` and compiled statically into the settings editor only, so the renderer and screensaver carry no localisation code and gain no DLL. Its zlib notice ships beside the executable. See [localisation](LOCALISATION-FOUNDATION.md) for the pinned version, the measurements taken before adoption and the one known runtime limitation.


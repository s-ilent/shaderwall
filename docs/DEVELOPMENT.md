# Developing ShaderWall

## Build and verify

Use an x64 Visual Studio Native Tools prompt with the Windows SDK and Python 3.11 or later. Fetch the pinned build-only Dear ImGui dependency explicitly before building the settings application:

```bat
python tools\imgui_dependency.py fetch
build.cmd
verify.cmd --quick
verify.cmd --full
```

Without ImGui, the build produces only the renderer, startup launcher and screensaver. The full verification/release gate requires the dependency and glslangValidator, SPIRV-Cross and FXC. See [code quality](CODE-QUALITY.md) and [release gates](RELEASE-GATES.md). Keep generated artifacts out of Git. Follow `AGENTS.md` for verification and formatting conventions.

For automated validation, use private off-screen targets and explicit isolated profiles. Do not capture the desktop, change display settings, register startup, restart Explorer or manipulate focus without separate approval. A clean release gate is an off-screen result, not approval to publish.

## Current documentation

The root README and the following guides are the supported user-facing documentation shipped with new distributions:

- [Quick start](QUICKSTART.md)
- [Settings editor and live profiles](SETTINGS-EDITOR.md)
- [Wallpaper library](WALLPAPER-LIBRARY.md)
- [Shader compatibility and authoring](COMPATIBILITY.md)
- [Screensaver](SCREENSAVER.md)

The implementation notes in `docs/` remain source-only. For specific subsystems, see [UI components](UI-COMPONENTS.md), [diagnostics](DIAGNOSTICS.md), [appearance](APPEARANCE.md), [live output and resources](LIVE-OUTPUT.md), [performance](PERFORMANCE.md), [visibility](VISIBILITY-RECOGNITION.md), and [static scheduling](STATIC-SHADERS.md).

## Historical records

`CHANGELOG.md` is the maintained version history. The earlier per-version READMEs and baseline, maintenance and UI-refinement notes were removed during the 0.17 documentation cleanup.

The statically compiled toml++ 3.4.0 header and MIT notice are vendored; builds do not fetch it. The source checkout also contains `docs/CONFIGURATION.md`.

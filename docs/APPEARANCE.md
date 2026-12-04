# Settings editor appearance

Open **Appearance** in ShaderWallSettings.exe. Graphite is the default. The other presets are Spectrum-inspired, Tokyo Night-inspired, Catppuccin-inspired, and Fluent-inspired light; Follow Windows selects Graphite or light from the current user's `AppsUseLightTheme` preference (dark fallback when unavailable). These are original style implementations, not ports of third-party ImGui theme code. No new dependency beyond pinned Dear ImGui 1.92.5. The program reads locally installed Segoe UI and Consolas fonts when present and otherwise uses ImGui's default font. No fonts are bundled.

Changes preview live, with application of the complete style deferred until the next frame, outside the ImGui frame. **Save appearance** writes `%LOCALAPPDATA%\ShaderWall\appearance.ini` atomically. When launched with `--config FILE`, preferences are isolated at `FILE.appearance.ini`. Opening the editor never creates either file. Invalid appearance files retain the default and report the error; save explicitly to replace. Unsaved appearance changes are session-only. Reset restores defaults in memory; save to persist. The separate **Save profile** action still writes wallpaper settings only.

Import/Export appearance use the native file dialogs. Files contain the selected preset, optional RGB accent, compact/comfortable density and UI scale (0.85–1.5), not arbitrary shader data or executable code. Example:

```ini
version=1
theme=graphite
density=comfortable
scale=1
custom_accent=false
accent=76aaa5
```

Accents are adjusted to maintain visibility on control surfaces; the chosen color in the picker remains the requested value. This is not a full accessibility certification. UI scale multiplies native window DPI and is reapplied from a fresh style on each change, avoiding cumulative scaling. The navigation sidebar switches to a combo when space is limited. Profile actions and a scrollable status area remain below the scrolling content. Toggles use public ImGui navigation APIs; keyboard focus, activation and disabled behavior should be validated on Windows. The editor's swapchain remains SDR. Preview images are not tinted by the UI.

The 0.13 library used a selected-item thumbnail list; 0.14 adds the [thumbnail grid](WALLPAPER-LIBRARY.md). Icon font, diagnostic charts and arbitrary custom palette files are deferred. There is no change to renderer, adaptive scheduler, IPC, import worker or screensaver behavior.

## Validation

Run `validate_editor.cmd`, then the full release gate on the actual pinned ImGui source. Theme model tests validate schema, contrast, hostile/malformed files, preset round trips and system fallback. Hidden WARP tests exercise each preset, themed controls, and noncumulative scaling; the existing final draw readback remains in the validator. They do not load or save user preferences. They do not establish visual quality, actual keyboard interaction, high-DPI layout, OS preference switching or native dialog behavior.

With permission use an isolated `--config FILE` and test all presets, system theme following (do not change Windows settings without permission), accents, compact mode, scale and DPI transitions; verify profile settings remain unchanged when saving appearance. Check navigation, previews, thumbnails, library imports, diagnostic text and fixed action area at small and large window sizes. Test actual keyboard operation of switches. No desktop capture or foreground manipulation without permission.

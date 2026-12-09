# Appearance

The settings editor ships five original palettes. Graphite is the default; Spectrum, Tokyo Night and Catppuccin are inspired by those schemes without porting their code; Fluent-inspired light is a light palette. **Follow Windows** selects Graphite or the light palette from the current user's `AppsUseLightTheme` value and falls back to Graphite when the value is unavailable.

## Controls

| Control | Effect |
|---|---|
| Palette | Preset, or Follow Windows. |
| Custom accent | Enables the accent picker. |
| Compact controls | Switches between compact and comfortable density. Spacing, padding, corner radii, type sizes, control minimums and thumbnail size all follow it. |
| UI scale | 0.85–1.5, multiplied onto the window DPI. |

Changes preview live and the complete style is applied on the next frame, outside the ImGui frame. Accents are adjusted for visibility on control surfaces; the picker keeps the requested value. Density and scale are applied from a fresh baseline so repeated changes do not compound. Tabs use a scroll-fitting tab bar, and profile actions stay in a footer row below the scrolling content. The editor swapchain remains SDR and preview images are not tinted by the palette.

This is not an accessibility certification.

## Files

**Save appearance** writes `%LOCALAPPDATA%\ShaderWall\appearance.toml` atomically. With `--config FILE`, preferences are isolated at `FILE.appearance.toml`. Opening the editor never creates either file. An invalid file leaves the default palette in place and reports the error; saving replaces it. Unsaved changes are session-only, and **Reset** restores defaults in memory until saved. **Save profile** writes wallpaper settings only and does not touch appearance.

Import and Export use native file dialogs. The file carries the theme, density, scale and optional accent, not shader data or code.

```toml
version = 1
theme = 'graphite'
density = 'comfortable'
scale = 1
custom_accent = false
accent = '76aaa5'
```

Installed Segoe UI and Consolas are used when present; otherwise the editor uses ImGui's default font. No fonts are bundled. Yu Gothic, Meiryo or MS Gothic is merged into each loaded face as a glyph fallback, so translated text and Unicode profile names draw even though the Latin faces lack those glyphs. An install with none of the three keeps a Latin-only atlas.

## Validation

`validate_editor.cmd` runs `theme_test` and the real ImGui draw/readback test. `theme_test` covers preset lookup, follow-system selection, accent parsing, serialization round-trip and per-field equality.

Supervised checks: each palette in light and dark, compact and comfortable density, UI scale across mixed-DPI monitors, import and export, invalid file handling, and contrast of custom accents.

## References

- [src/theme_model.h](../src/theme_model.h)
- [src/ui/theme_palette.h](../src/ui/theme_palette.h)
- [src/ui/ui_typography.h](../src/ui/ui_typography.h)
- [src/ui/theme_imgui.h](../src/ui/theme_imgui.h)
- [src/settings_editor.cpp](../src/settings_editor.cpp)
- [tests/theme_test.cpp](../tests/theme_test.cpp)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

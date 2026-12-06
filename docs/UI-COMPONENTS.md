# Editor component layer

The settings editor is built from a portable component set under `src/ui/`. The layer is editor-only; the renderer, profile format and package format are unaffected.

## The boundary

`src/ui/` may include only its own headers, Dear ImGui (`imgui.h`, `misc/cpp/imgui_stdlib.h`) and the C++ standard library. A header in `src/ui/` that reaches a ShaderWall header has broken the boundary, even transitively.

`verify --quick` enforces this. The `ui-boundary` stage walks the include closure of every `src/ui/*.h` and fails with the offending chain. That stage is a structural check: it proves a second host would not inherit ShaderWall, not that the layer is pleasant to adopt.

## Modules

Portable, under `src/ui/`:

| Module | Responsibility |
|---|---|
| `ui_layout.h` | Metrics, sidebar and workspace geometry, form and numeric columns, measured row flow. No ImGui, Windows or product dependency. |
| `theme_palette.h` | Semantic palettes, contrast, blending and readable tints. No ImGui or TOML. |
| `theme_imgui.h` | Applies a resolved `Style` to `ImGuiStyle` from a fresh baseline, scaling once. |
| `ui_icons.h` | Line glyphs drawn with the window draw list. No icon font or texture atlas. |
| `ui_imgui.h` | Scaling, command rows, property forms, fields, buttons, sections, captions and the master/detail split. |
| `ui_pages.h` | The `Page` descriptor, injected `Chrome` identity and glyph, grouped navigation. |
| `ui_workspace.h` | Identity line, navigation column, page frame and measured footer. |
| `ui_notices.h` | Per-scope status notices and the footer contract, with host-supplied wording. |
| `ui_document.h` | Load, dirty, save, revert and repair state for an edited settings file. |
| `ui_gallery_model.h` | Grid layout and bounded `Cache<Key, Value>` residency. |
| `ui_plot.h` | Axis-gridded series plot with a primary and secondary series, gaps, hover readout and state bands, driven by a host-filled `SeriesView`. |

ShaderWall adapters, under `src/`:

| Module | Responsibility |
|---|---|
| `theme_model.h` | The versioned appearance preference document, its TOML form and the palette resolver. |
| `editor_scope.h` | The five named scopes, the footer wording and the discard prompts. |
| `gallery_model.h` | Wallpaper filtering and the `swlibrary`-keyed cache alias. |
| `gallery_view.h` | Gallery cards, grid, inline picker and toolbar over `swlibrary::Entry`. |
| `gallery_imgui.h` | D3D11 thumbnail cache adapter. |
| `diagnostic_imgui.h` | Maps diagnostic samples onto `ui_plot` and keeps the product's units, wording and state colours. |
| `display_controls.h` | The display and performance form. Product-specific by design. |
| `parameter_controls.h` | Typed shader parameter controls. Product-specific by design. |

`theme_imgui::semiboldFont` is a process-wide font handle. One ImGui context per process is assumed.

## Layout

`workspace()` owns the root layout: the identity line, the navigation column ordered by each page's group string, the scrolling page frame and the measured footer. `workspace_layout()` computes the reserved footer height from the same `row_height()` call that later draws it, so a wrapped command row cannot overlap the page.

Navigation takes effect on the following frame. The footer is built for the page that is currently drawn, so a footer command never acquires the newly selected page's state. Keep that ordering.

Page order is defined once, in the editor's `build_pages()`. Navigation dispatch, scope resolution and the page export resolve indices from that list rather than recomputing an offset from the display count. Reordering pages therefore cannot hand one page another page's save controls.

## Writing a page

Declare fields, commands and state. Do not do cursor arithmetic, unconditional spacer stacks, or paint over stock widgets. Callbacks passed to widgets are frame-local: do not store them, and do not mutate a container while a view iterates it.

Use the stock ImGui widget wherever one exists; it owns focus, ID generation, keyboard activation and disabled state. Draw-list styling belongs in an adapter.

Titles and labels are literal text. A string containing `##` is drawn as text, not interpreted as an ImGui identifier.

## Testing

| Test | Covers |
|---|---|
| `ui_layout_test` | Row flow, numeric and form columns, sidebar and split geometry, notice routing and footer policy. |
| `ui_portable_test` | The layer against a toy domain: workspace, notices, document, cache, grid and plot. Includes nothing outside `src/ui/`. |
| `ui_imgui_test` | The real product fixture: workspace, gallery, fields and display controls, plus pointer interaction. |
| `ShaderWallSettings.exe --self-test` | The real Win32/DX11 draw path on WARP, preview pixel readback, chart geometry, appearance presets and the gallery cache. |

`validate_editor.cmd` runs all of them. These are draw-and-readback and interaction tests, not visual comparisons. Runtime shader execution, desktop capture and real user profiles are not involved.

`ShaderWallSettings.exe --export-pages DIR` renders each page to a PNG for visual comparison. `tools/compare_pages.py` reports per-page differences in RGB with a bounding box. Two pages are not byte-stable between builds: General renders the probe filename, and Diagnostics renders relative-time samples anchored to a wall clock. Compare with the other pages, and treat a difference confined to those regions as expected.

Supervised review should use the actual editor at 940 x 780, at narrower widths and high DPI, in light and dark palettes, with long profile names and a long compiler error.

## Deliberate decisions

`swtheme::toggle` and `swui::toggle` are two widgets, not a duplicate. The first is a custom-painted switch used to prove custom widgets submit geometry; the second is the compact in-form checkbox the product uses.

`swtheme::labeled_slider` and `swtheme::combo_chevron` currently have no caller. They are candidates for removal, not removed. Do not treat their presence as evidence they are used.

`ui_document.h` is not yet adopted by the editor. Binding it to the existing profile members would need aliasing that costs more than the duplication it removes. The component is tested and ready; adopting it is follow-up work.

## References

- [src/ui/](../src/ui/)
- [src/ui/ui_workspace.h](../src/ui/ui_workspace.h)
- [src/ui/ui_plot.h](../src/ui/ui_plot.h)
- [src/display_controls.h](../src/display_controls.h)
- [src/gallery_view.h](../src/gallery_view.h)
- [src/gallery_imgui.h](../src/gallery_imgui.h)
- [src/theme_model.h](../src/theme_model.h)
- [tests/ui_layout_test.cpp](../tests/ui_layout_test.cpp)
- [tests/ui_portable_test.cpp](../tests/ui_portable_test.cpp)
- [tests/ui_imgui_test.cpp](../tests/ui_imgui_test.cpp)
- [tools/compare_pages.py](../tools/compare_pages.py)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

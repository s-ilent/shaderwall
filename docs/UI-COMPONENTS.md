# Editor component layer

The settings editor is built from a portable component set under `src/ui/`. The layer is editor-only; the renderer, profile format and package format are unaffected.

## The boundary

`src/ui/` may include only its own headers, Dear ImGui (`imgui.h`, `misc/cpp/imgui_stdlib.h`) and the C++ standard library. A header in `src/ui/` that reaches a ShaderWall header has broken the boundary, even transitively.

`verify --quick` enforces this. The `ui-boundary` stage walks the include closure of every `src/ui/*.h` and fails with the offending chain. That stage is a structural check: it proves a second host would not inherit ShaderWall, not that the layer is pleasant to adopt.

## Modules

Portable, under `src/ui/`:

| Module | Responsibility |
|---|---|
| `ui_layout.h` | Metrics, sidebar and workspace geometry, form and numeric columns, measured row flow. Publishes the applied density. No ImGui, Windows or product dependency. |
| `theme_palette.h` | Semantic palettes, contrast, blending and readable tints. No ImGui or TOML. |
| `theme_imgui.h` | Applies a resolved `Style` to `ImGuiStyle` from a fresh baseline, scaling once. |
| `ui_typography.h` | Face roles and their fallback order, plus the resolved handles. Platform discovery is the host's job. |
| `ui_icons.h` | Line glyphs drawn with the window draw list. No icon font or texture atlas. |
| `ui_imgui.h` | Scaling, command rows, property forms, fields, the path-plus-Browse field, buttons, sections, captions and the master/detail split. |
| `ui_pages.h` | The `Page` descriptor, injected `Chrome` identity and glyph, grouped navigation. |
| `ui_workspace.h` | Identity line, navigation column, page frame and measured footer. |
| `ui_notices.h` | Per-scope status notices and the footer contract, with host-supplied wording. |
| `ui_document.h` | Load, dirty, save, revert and repair state for an edited settings file. |
| `ui_gallery_model.h` | Grid layout, bounded `Cache<Key, Value>` residency, and the `ItemView` card description with its filtering rules. No ImGui. |
| `ui_gallery.h` | Gallery cards, grid, inline picker and toolbar over `ItemView`. |
| `ui_plot.h` | Axis-gridded series plot with a primary and secondary series, gaps, hover readout and state bands, driven by a host-filled `SeriesView`. |

ShaderWall adapters, under `src/`:

| Module | Responsibility |
|---|---|
| `theme_model.h` | The versioned appearance preference document, its TOML form and the palette resolver. |
| `editor_scope.h` | The five named scopes, the footer wording and the discard prompts. |
| `gallery_model.h` | Wallpaper filtering, the `swlibrary::Entry` to `ItemView` conversion, and the keyed cache alias. |
| `gallery_imgui.h` | D3D11 thumbnail cache adapter. |
| `diagnostic_imgui.h` | Maps diagnostic samples onto `ui_plot` and keeps the product's units, wording and state colours. |
| `display_controls.h` | The display and performance form. Product-specific by design. |
| `parameter_controls.h` | Typed shader parameter controls. Product-specific by design. |

`theme_imgui::semiboldFont` and `swui::semibold_handle()` are process-wide font handles. One ImGui context per process is assumed.

The editor supplies the Windows face paths; the roles and fallback order are policy in `ui_typography.h`. A role with no usable face leaves its handle null and the interface falls back rather than failing.

## Layout

`workspace()` owns the root layout: the identity line, the navigation column ordered by each page's group string, the scrolling page frame and the measured footer. `workspace_layout()` computes the reserved footer height from the same `row_height()` call that later draws it, so a wrapped command row cannot overlap the page.

Navigation takes effect on the following frame. The footer is built for the page that is currently drawn, so a footer command never acquires the newly selected page's state. Keep that ordering.

Page order is defined once, in the editor's `build_pages()`. Navigation dispatch, scope resolution and the page export resolve indices from that list rather than recomputing an offset from the display count. Reordering pages therefore cannot hand one page another page's save controls.

Selection is drawn as an accent bar plus a background tint, so it does not depend on colour alone. Keyboard focus is visible whenever navigation is in use (`ConfigNavCursorVisibleAlways`); the `NavCursor` colour is the palette accent, which is contrast-checked for the panel and control surfaces.

## Density

The style adapter publishes the applied density, and `swui::metrics()` reads it. A compact layout changes type size, control minimums and thumbnail size as well as spacing, so it is genuinely smaller rather than merely tighter. Anything measuring itself must call `metrics()` rather than hardcoding a density.

## State

Each persisted settings file is a `swui::Document`. The editor keeps the familiar field names as references onto the document, so call sites did not change. `save()` runs: validate, external-edit check, serialize, pre-write hook, write, commit, post-write hook. The pre-write hook is where the profile decides live compatibility, because that decision must be made against the state being replaced.

`Document` takes its equality predicate as a callable, so `swmulti::same` and `swsaver::same` are used directly, and an already-parsed load uses `load_value()` because an overload would lose to the parse template for a non-callable argument.

## Card content

A gallery card is described by `ItemView`: a stable key, literal title, detail line, search text and a filter tag. The host decides every string, including whether compact mode shortens the detail. An empty filter tag matches any selection.

## Writing a page

Declare fields, commands and state. Do not do cursor arithmetic, unconditional spacer stacks, or paint over stock widgets. Callbacks passed to widgets are frame-local: do not store them, and do not mutate a container while a view iterates it.

Use the stock ImGui widget wherever one exists; it owns focus, ID generation, keyboard activation and disabled state. Draw-list styling belongs in an adapter. If a widget pushes an ID, it must pop exactly as many as it pushes.

Titles and labels are literal text. A string containing `##` is drawn as text, not interpreted as an ImGui identifier.

## Testing

| Test | Covers |
|---|---|
| `ui_layout_test` | Row flow, numeric and form columns, sidebar and split geometry, density propagation, notice routing and footer policy. |
| `ui_portable_test` | The layer against a toy domain: workspace, notices, document with its pre-write hook, cache, grid, gallery matching and plot. Includes nothing outside `src/ui/`. |
| `ui_imgui_test` | The real product fixture: workspace, gallery, fields and display controls, pointer interaction, and keyboard navigation reaching pages and activating commands. |
| `gallery_test` | Gallery matching and the bounded cache, without ImGui. |
| `ShaderWallSettings.exe --self-test` | The real Win32/DX11 draw path on WARP, preview pixel readback, chart geometry, appearance presets, document save/revert/external-edit, and the gallery cache. |

`validate_editor.cmd` runs all of them, then exports every page twice and compares the two sets. These are draw-and-readback and interaction tests, not visual comparisons against a reference image.

## Reproducible page export

`ShaderWallSettings.exe --export-pages DIR` renders each published page to a PNG. The export pins the render epoch and uses a fixed fixture profile name, so two exports of the same build are byte-identical.

`tools/compare_pages.py BEFORE AFTER [PAGE...]` exits non-zero when any page differs, and reports the pixel count and bounding box per page. Comparing two exports of this build proves reproducibility; it cannot say whether either export is the right picture. Pass page names after the two directories to compare a subset. It needs Pillow, which the verification tooling already uses, and no reference images are committed, so it detects nondeterminism rather than a rendering change.

The appearance page is not exported: it previews its own controls and is not part of the published page set.

## Deliberate decisions

`swui::toggle` is the in-form checkbox and `swui::button` is the command button, including the primary variant. The earlier `swtheme::toggle` and `swtheme::primary` were custom-painted duplicates whose only consumer was the exercise that drew them, and no assertion tied them to a rendered result, so they were removed.

No screen reader or assistive technology bridge exists. Focus visibility, selection that does not rely on colour alone, and contrast-checked palettes are present; comprehensive assistive technology support is not, and is not claimed.

## References

- [src/ui/](../src/ui/)
- [src/ui/ui_workspace.h](../src/ui/ui_workspace.h)
- [src/ui/ui_gallery.h](../src/ui/ui_gallery.h)
- [src/ui/ui_document.h](../src/ui/ui_document.h)
- [src/ui/ui_typography.h](../src/ui/ui_typography.h)
- [src/ui/ui_plot.h](../src/ui/ui_plot.h)
- [src/display_controls.h](../src/display_controls.h)
- [src/gallery_model.h](../src/gallery_model.h)
- [src/gallery_imgui.h](../src/gallery_imgui.h)
- [src/theme_model.h](../src/theme_model.h)
- [tests/ui_layout_test.cpp](../tests/ui_layout_test.cpp)
- [tests/ui_portable_test.cpp](../tests/ui_portable_test.cpp)
- [tests/ui_imgui_test.cpp](../tests/ui_imgui_test.cpp)
- [tools/compare_pages.py](../tools/compare_pages.py)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

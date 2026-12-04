# Editor component layer

The settings editor shares its layout and widget code with a portable test harness. The layer is editor-only; the renderer, profile format and package format are unaffected.

## Modules

| Module | Responsibility |
|---|---|
| `ui_layout.h` | Logical metrics, minimum/preferred/grow row constraints and measured form columns. No Win32 or ImGui dependency. |
| `ui_imgui.h` | Workspace, tab host, master/detail split, command row, property form, numeric range, toggle and status bar. Owns cursor arithmetic and DPI scaling. |
| `display_controls.h` | Declarative display and performance controls shared by the product and the test fixture. |
| `gallery_view.h` | Platform-neutral gallery and toolbar. The host supplies texture lookup. |
| `gallery_imgui.h` | D3D11 thumbnail cache adapter for the ImGui gallery. |
| `theme_imgui.h` | Palette and metric application. Styles start from a fresh baseline on every update and scale once. |

Callbacks passed to widgets must be frame-local: do not store them, and do not mutate a container while a view iterates it. Use standard ImGui input and navigation; restrict draw-list styling to adapters. New pages specify fields, commands and state rather than page-local width arithmetic, unconditional spacer stacks or paint-over of stock widgets.

## Layout

The workspace owns the root layout, a scroll-fitting tab bar and a measured footer. Tabs are General, one per connected display, then Library. General holds application actions, profile details, workload suspension, shared adapter budget, defaults for new displays, appearance and system diagnostics. A display tab splits the wallpaper gallery from the settings pane, which holds preview, display controls and a collapsible diagnostics panel. Library is standalone and has no writable settings pointer.

The footer reserves space for profile save, reload and a one-line status; long errors open in a scrollable details modal. Display labels come from saved profile names or the EDID description, never enumeration order.

## Testing

`validate_editor.cmd` builds and runs `ui_layout_test` and `ui_imgui_test`. The latter compiles the pinned ImGui sources and renders the real Win32/DX11 draw path into an application-owned WARP target, then reads it back. It exercises the editor pages, chart geometry, preview pixels, shader replacement, library imports, appearance presets and the gallery cache. This is a draw and readback test, not a visual comparison or an interaction test. Runtime shader execution, desktop capture and real user profiles are not involved.

Supervised review should use the actual editor at 940 x 780, at narrower widths and high DPI, in light and dark palettes, with long profile names and a long compiler error.

## References

- [src/ui_layout.h](../src/ui_layout.h)
- [src/ui_imgui.h](../src/ui_imgui.h)
- [src/display_controls.h](../src/display_controls.h)
- [src/gallery_view.h](../src/gallery_view.h)
- [src/gallery_imgui.h](../src/gallery_imgui.h)
- [src/theme_imgui.h](../src/theme_imgui.h)
- [tests/ui_layout_test.cpp](../tests/ui_layout_test.cpp)
- [tests/ui_imgui_test.cpp](../tests/ui_imgui_test.cpp)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

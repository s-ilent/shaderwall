# Settings editor component layer

Based on the uploaded working-tree snapshot (a446313 plus the supplied local renderer changes). This patch is editor-only; the renderer, package format and profile serialization are unchanged. It is not a Windows-validated release.

## Contract

- `ui_layout.h`: logical metrics, min/preferred/grow row constraints, measured form columns. No Win32 or ImGui dependency.
- `ui_imgui.h`: reusable workspace, tab host, master/detail split, command row, property form, numeric range, checkbox and status/action bar. It owns cursor arithmetic and the scaling conversion. Callbacks must be frame-local; do not store them or mutate a container while a view is iterating over it. Use existing ImGui input and navigation, with visual draw-list styling restricted to adapters.
- `display_controls.h`: declarative display properties and budget controls, shared by the product and the test fixture.
- `gallery_view.h`: platform-neutral gallery and toolbar. Host supplies texture lookup. `gallery_imgui.h` is only the D3D11 cache adapter. Do not invalidate resources referenced by the current draw list; the existing cache defers invalidation.
- `theme_imgui.h`: central metric/palette application. Styles start from a fresh baseline on every update, then scale once. Tab colors are explicit rather than inherited from ImGui defaults.

Application pages should specify fields, commands and state. Avoid new page-local width calculations, unconditional spacer stacks and paint-over of stock widget internals. New layouts should be developed in the portable harness before changing the Windows host. Legacy diagnostics widgets and modal implementations are not all migrated yet.

## Workflow

The gallery is shared data, displayed on each monitor tab. Clicking a thumbnail stages the shader and its declared HDR/SDR mode for the active display. The inspector holds preview and per-display controls. General holds application and global configuration. The preview is explicit. Imports are asynchronous and modal. Existing Apply, restart requirements, profile persistence and stable monitor identity remain. Creating a new monitor override is still structural. Monitor diagnostics match saved profile labels rather than assuming the engine's output order matches enumeration order.

## Independent development

Run `tools/test_ui.sh` on Linux with the pinned ImGui source already present (`third_party/imgui`). Optionally set `SWUI_FONT` and `SWUI_SEMIBOLD` to locally installed fonts. `SANITIZE=1` enables ASan/UBSan. Output: two PPM files rendered from actual ImGui draw commands and the generated font texture, with synthetic wallpaper art. The portable fixture exercises the shared widgets; it is not the entire Windows Editor host or a D3D11 screenshot. `validate_editor.cmd` also compiles and runs these two tests on Windows before the existing staged self-test.

No desktop capture, runtime shader execution or real user profiles are involved in the portable test. The Windows executable still needs a native compile and hidden validation. Keep Windows integration changes scoped to defects; do not reinterpret the visual design while integrating.

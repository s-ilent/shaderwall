# Wallpaper library

The editor keeps a local wallpaper collection at `%LOCALAPPDATA%\ShaderWall\library`. Profiles share it. Opening the editor does not create the directory; the first import does. An entry holds a title, an explicit SDR or HDR mode, one runtime payload and an optional 320 x 180 RGBA8 thumbnail.

## Seeding

When the library is empty and the editor starts, it imports the eight bundled HLSL wallpapers from `shaders`:

| Title | File |
|---|---|
| Aurora | `aurora.hlsl` |
| Gradient | `gradient.hlsl` |
| Static Gradient | `static-gradient.hlsl` |
| Caustics: Folds | `caustic-folds.hlsl` |
| Caustics: Jacobian | `caustic-jacobian.hlsl` |
| Caustics: Voronoi | `caustic-voronoi.hlsl` |
| Caustics: Basin | `caustic-basin.hlsl` |
| Aurora HDR | `hdr-aurora.hlsl` |

Missing thumbnails are rendered one at a time while the dialog is open, so a fresh install shows images instead of an empty grid. Import failures are reported with the first error.

## Gallery

The grid uses one to six columns depending on available width, clips rows and supports keyboard selection. Title and SDR/HDR filters preserve entry identity, and a selected entry stays selected when filtered out. Cards show cached thumbnails only; browsing executes no shaders. Missing or corrupt thumbnails show placeholders and can be retried with Refresh library.

The editor-only cache holds at most 48 slots, including negative entries, and loads at most four new thumbnails per frame. Texture references used in the current frame cannot be evicted, and invalidation is deferred. The cache is cleared when leaving Library or minimising the editor.

## Importing

| Input | Handling |
|---|---|
| `.hlsl` | Copied, wrapped and compiled by the native HLSL compiler at import. |
| `.dxbc` | Copied and checked for the ShaderWall ABI header. |
| `.swp` | Copied and structurally checked, including SDR/HDR mode. |
| `.glsl` | Translated to DXBC in a cancellable child process with a 180-second limit. |
| Shadertoy `.json` | Packed to SWP in the same kind of child job; textures and cubemaps need a local asset map. |

No rendering occurs during import. Shader inputs are capped at 8 MiB, SWP at 256 MiB. Python and the external compilers must already be available on `PATH`; the import-tools package ships scripts, not compiler binaries. Runtime-only builds can still import HLSL, DXBC and SWP.

For JSON with textures or cubemaps, supply an asset-map JSON with **Choose map**. Paths are relative to the map; cubemap faces are listed in `+X,-X,+Y,-Y,+Z,-Z` order.

```json
{"/media/a/noise.png": "noise.png", "/media/a/cube.png": ["px.png","nx.png","py.png","ny.png","pz.png","nz.png"]}
```

The importer never downloads assets. An unsupported pass or a missing mapping returns compiler diagnostics without publishing an incomplete entry. The compiled result is self-contained; editable GLSL/JSON source and asset maps are not retained, so keep the originals.

Imported entries are immutable. Library IDs are unrelated to titles, so duplicate titles never overwrite an item. There is no rename, delete or bulk-import UI; manage copies with the editor closed and do not let profiles refer to removed entries. Interrupted staging directories are ignored and may be removed manually when no import is running.

## Applying an entry

On a display tab, select a card to stage that entry for the display, then save the profile. The Library tab is standalone: it imports, filters and captures thumbnails but does not assign an entry. Staging changes no files until **Save profile**. The output mode must match the entry; switching a profile between SDR and HDR remains a structural change. HDR DXBC has no mode tag, so the selected mode is an author declaration. An explicit **Thumbnail** action captures a completed preview frame.

## Validation

`validate_editor.cmd` runs the portable library and gallery model tests plus a hidden WARP self-test covering native HLSL import, failed and cancelled cleanup, thumbnail capture and exact upload/readback. It also imports the real GLSL and graph fixtures through `ShaderWallSettings.exe --self-test-import` and rejects a missing asset map.

Supervised checks: import GLSL and JSON with a real toolchain, fail a missing asset mapping, cancel an in-flight job, use Unicode titles and paths, reject a mode mismatch, apply to one display, confirm no profile change on import alone, browse without shader draws, and close the editor during an import.

## References

- [src/library_model.h](../src/library_model.h)
- [src/library_win.h](../src/library_win.h)
- [src/gallery_model.h](../src/gallery_model.h)
- [src/gallery_view.h](../src/gallery_view.h)
- [src/gallery_imgui.h](../src/gallery_imgui.h)
- [src/settings_editor.cpp](../src/settings_editor.cpp)
- [tools/pack_wallpaper.py](../tools/pack_wallpaper.py)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

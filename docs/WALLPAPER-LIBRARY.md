# Wallpaper library

The editor keeps a local wallpaper collection at `%LOCALAPPDATA%\ShaderWall\library`. Profiles share it. Opening the editor does not create the directory; the first import does. An entry holds a title, an explicit SDR or HDR mode, one runtime payload and an optional 320 x 180 RGBA8 thumbnail.

## Seeding

The bundled set is described by `defaults.toml`, which ships beside the executable rather than inside the user profile. Each `[[bundled]]` entry names a catalogue id, a file under `shaders` and a title. Adding, renaming or updating a bundled wallpaper therefore edits that one shipped file and the shader sources: no code change and no profile change.

An entry is **linked**, not copied. The library folder holds the user's title, the explicit SDR or HDR mode, an optional `thumbnail.rgba`, and a `bundled.txt` recording the catalogue id. The payload is read from the install directory on every scan, so a bundled update appears in the library without rewriting anything, and the library never diverges from the shipped artwork.

| Situation | Behaviour |
|---|---|
| No entry, no marker line | A linked folder is created and `bundled:<id>` is appended to `seeded.txt` |
| Marker lists the id, or the title is present | Skipped, so a deliberate deletion stays deleted |
| Pre-existing copy | Left untouched; no second card is added. An older install copied bundled wallpapers, so this is the upgrade case — see **Adopting a copy** below |
| Catalogue id removed, or its file missing | The folder is skipped as malformed; browsing continues. A profile naming that id shows a missing-wallpaper row rather than failing to open |

`seeded.txt` holds one line per offered entry. Older installs wrote bare titles and are still read correctly.

Missing thumbnails are rendered one at a time while the dialog is open, so a fresh install shows images instead of an empty grid. Import failures are reported with the first error.

## Adopting a copy

An install that predates linking holds **copies** of the bundled wallpapers: the folder has a real payload and no `bundled.txt`, so a later bundled update never reaches it. The library offers **Adopt updated bundled wallpapers** when such a folder exists and its bytes are identical to either the copy that ships now **or a payload recorded in `payload-history.toml`**. That file lists the fingerprints of every version that shipped under each catalogue id, so an untouched copy is still recognised after the bundled shader has been updated. A copy matching neither is refused, because nothing distinguishes it from one the user edited. The action writes the catalogue id into the folder and renames the old payload to `retired-wallpaper.<ext>`, which is kept so a saved profile that still names that path keeps loading. Adoption is never automatic, never matches on title alone, and an edited copy (different bytes) is not offered.

Adoption is crash-safe. The payload is renamed first and `bundled.txt` is written atomically as the single commit point; a failure rolls the payload back, and a crash before the commit is undone by a repair pass that runs before each library scan. A folder therefore never claims a catalogue id while still holding a duplicate payload, nor claims one with no payload at all. Applying a wallpaper afterwards stores `bundled:<id>`, so the output follows future bundled updates.

## Thumbnail validity

A cached picture is valid only for the bytes that produced it. Each entry carries `thumbnail.sha`, a hash of the payload combined with a rendering-policy string. When the payload changes — including when a bundled shader updates underneath a linked entry — that entry's thumbnail is regenerated on the next library refresh and every other thumbnail is left alone, so an application update never re-renders the whole library. A missing or mismatched stamp counts as stale, which regenerates each entry once after this rule was introduced.

## Assigning a bundled wallpaper

A profile, or the screensaver, stores `shader = 'bundled:<id>'` for a linked entry and an absolute payload path for a local import. The id is resolved through `defaults.toml` whenever the shader is loaded, so the assignment follows the install: moving the application or updating a bundled shader needs no profile edit. An id that no longer exists is reported on that output and leaves the others running. See [configuration](CONFIGURATION.md) for the schema.

## Gallery

The grid uses one to six columns depending on available width, clips rows and supports keyboard selection. Title and SDR/HDR filters preserve entry identity, and a selected entry stays selected when filtered out. Cards show cached thumbnails only; browsing executes no shaders. Missing or corrupt thumbnails show placeholders and can be retried with Refresh library.

The editor-only cache holds at most 48 slots, including negative entries, and loads at most four new thumbnails per frame. Texture references used in the current frame cannot be evicted, and invalidation is deferred. The cache is cleared when leaving Library or minimising the editor.

## Importing

| Input | Handling |
|---|---|
| `.hlsl` | Copied, wrapped and compiled by the native HLSL compiler at import. |
| `.swg` | Copied and parsed as graph source. |
| `.glsl` | Translated to HLSL source in a cancellable child process with a 180-second limit. |
| Shadertoy `.json` | Translated the same way; textures and cubemaps need a local asset map. |

Shader source is the only supported wallpaper format. Compiled DXBC, DXIL and
compiled-only SWP files are internal cache representations and are neither
importable nor assignable, so the import dialog does not offer them.

No rendering occurs during import. Shader inputs are capped at 8 MiB. Python and
the external compilers must already be available on `PATH`; the import-tools
package ships scripts, not compiler binaries. Runtime-only builds can still
import HLSL and graph source.

For JSON with textures or cubemaps, supply an asset-map JSON with **Choose map**. Paths are relative to the map; cubemap faces are listed in `+X,-X,+Y,-Y,+Z,-Z` order.

```json
{"/media/a/noise.png": "noise.png", "/media/a/cube.png": ["px.png","nx.png","py.png","ny.png","pz.png","nz.png"]}
```

The importer never downloads assets. An unsupported pass or a missing mapping returns compiler diagnostics without publishing an incomplete entry. The translated HLSL and its shader-input schema are stored, so either backend can rebuild the wallpaper. The original GLSL/JSON and the asset map are not retained, so keep the originals.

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
- [src/ui/ui_gallery.h](../src/ui/ui_gallery.h)
- [src/gallery_imgui.h](../src/gallery_imgui.h)
- [src/settings_editor.cpp](../src/settings_editor.cpp)
- [tools/pack_wallpaper.py](../tools/pack_wallpaper.py)
- [validate_editor.cmd](../validate_editor.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

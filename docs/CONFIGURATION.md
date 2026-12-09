# Configuration files

ShaderWall uses TOML 1.0 for settings. The files in `%LOCALAPPDATA%/ShaderWall/`
are `settings.toml` (single output), `multi.toml` (multiple outputs),
`screensaver.toml` and `appearance.toml`. Old INI files are not read or deleted.
Open the editor and save a new profile or use `--save-settings`.

`--print-settings` prints TOML; `--config FILE` accepts the same format.
Unknown keys, duplicate keys, incorrect types and invalid application values
are rejected. Strings are quoted. Single-quoted TOML strings preserve Windows
backslashes; double-quoted strings use TOML escapes. Whitespace and comments
follow TOML syntax. Saving replaces the document canonically rather than
preserving hand-written comments. Atomic replacement behaviour is unchanged.

```toml
version = 2
mode = "all"

[defaults]
fps = 20
scale = 0.5
hdr = true
high_precision_sdr = true
pause_apps = ["Game.exe", "Other Game.exe"]

[[monitors]]
name = "Dell"
device = '\\?\DISPLAY#REPLACE_WITH_REAL_DEVICE_ID'
shader = 'shaders\aurora.hlsl'
fps = 30
```

Use actual device IDs from `--all --list`. Monitor order is preserved by the
array of tables. Each monitor inherits omitted settings from `[defaults]`.
Single-output settings use `version = 1`, with `monitor = "primary"` or a
physical device ID. `--multi` may import single-output **TOML** as before.
Screensaver settings use `version = 2` with `shader`, `fps`, `scale`, and `hdr`.
Appearance settings use `version = 1`; `theme`, `density`, `scale`,
`custom_accent`, and `accent` (six-digit hex string) are unchanged.

A file whose `version` is newer than the build reading it is still loaded: the
fields the build knows are applied and unknown fields are ignored. An older
build therefore starts after a newer one has saved the profile, instead of
refusing the whole file.

The CLI and settings UI still accept semicolon-separated application names;
only the persisted `pause_apps` representation is a TOML array.

## Bundled shader catalogue

`defaults.toml` ships beside `ShaderWall.exe` and describes the shader set the release includes. It is release data, not user configuration: editing it is how a bundled shader is added, renamed or retargeted, and no file in `%LOCALAPPDATA%\ShaderWall` needs to change.

```toml
version = 1

[default]
sdr = "aurora"
hdr = "aurora"

[[bundled]]
id = "aurora"
file = "aurora.hlsl"
title = "Aurora"
```

`[default]` selects the shader used when a profile stores `shader = ''`, per output mode. `[[bundled]]` lists the wallpapers offered to the library. `id` is a stable lower-case ASCII token, `file` is a bare filename under `shaders` with a `.hlsl` or `.swg` extension, and `title` is the display name. Ids, files and titles must each be unique, and every `[default]` value must name a declared id.

A profile or screensaver assignment may store `shader = 'bundled:<id>'` instead of a path. The id is resolved through the catalogue at load time, so the assignment follows updates to the bundled shader and survives moving the installation. `--print-settings` reports the resolved absolute path; `--save-settings` and the editor store the value as written.

If the file is missing, the application falls back to the built-in `aurora.hlsl` default with no bundled library entries. If it is present but invalid, the same fallback applies and a warning is written to stderr, which the quiet session log records. An unknown `bundled:<id>` is an error on that output only.

The catalogue is validated when the release is packaged, so a file naming a shader that was not included fails the build rather than the first launch.

## Dependency

toml++ 3.4.0, MIT, pinned to commit `30172438cee64926dc41fdd9c11fb3ba5b2ba9de`.
The amalgamated header is vendored in `third_party/tomlplusplus/toml.hpp` and
its notice in `TOMLPLUSPLUS-LICENSE.txt`. There is no additional runtime DLL.
Builds and release gates use the vendored files without network access.

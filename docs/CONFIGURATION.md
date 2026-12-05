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

The CLI and settings UI still accept semicolon-separated application names;
only the persisted `pause_apps` representation is a TOML array.

## Dependency

toml++ 3.4.0, MIT, pinned to commit `30172438cee64926dc41fdd9c11fb3ba5b2ba9de`.
The amalgamated header is vendored in `third_party/tomlplusplus/toml.hpp` and
its notice in `TOMLPLUSPLUS-LICENSE.txt`. There is no additional runtime DLL.
Builds and release gates use the vendored files without network access.

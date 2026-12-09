# Screensaver

`ShaderWall.scr` is a standalone Windows screensaver. It is a GUI-subsystem executable with no dependency on `ShaderWall.exe`, the tray, the desktop attachment or startup registration.

## Install

1. Keep the file in a permanent trusted location.
2. Right-click it and choose **Install**, or select it in Windows Screen Saver Settings.
3. Choose the idle timeout and any resume-security option in that dialog.

Windows on-screen instructions may place Install under **Show more options**. Installing is manual; the build and the validators never register the saver. To remove it, select another screensaver or None before deleting the file.

## Command line

| Invocation | Behaviour |
|---|---|
| `ShaderWall.scr /c` | Opens the Screensaver page of ShaderWall Settings when installed beside the saver. The native dialog remains a fallback for core-only builds. `/c:HWND` is also accepted. |
| `ShaderWall.scr /p HWND` | Windows child-preview protocol. Always SDR; resize and parent destruction are handled. |
| `ShaderWall.scr /s` | Fullscreen across all active monitors. Mouse or keyboard input exits. |

Launching `/s` manually is not a lock test; Windows owns locking, authentication and the idle timeout.

## Settings

Settings live in `%LOCALAPPDATA%\ShaderWall\screensaver.toml`, independently of the desktop profile. They are written atomically only on Apply in ShaderWall Settings or OK in the fallback dialog. Version 2 fields:

| Field | Meaning |
|---|---|
| `shader` | One shader for all outputs and the preview. Blank selects the embedded moving shader. |
| `fps` | 1–60, default 20. |
| `scale` | 0.1–1, default 0.5. |
| `hdr` | Allow HDR when Windows HDR is active (default true). |
| `packed_hdr` | Prefer packed 10-bit PQ HDR (default true); false requests FP16 scRGB. |
| `parameters` | Named native HLSL parameter overrides, edited in ShaderWall Settings; missing keys use the shader defaults. |

Defaults need no external assets. Custom inputs must be trusted absolute paths to `.hlsl` or `.swg`; import GLSL and JSON through the library so they are stored as source. An unreadable or invalid shader falls back to the embedded shader with a diagnostic, and a renderer that cannot initialise exits instead of covering the monitor incompletely.

Presentation uses the same display policy as wallpapers: SDR on ordinary displays, packed PQ HDR when HDR is allowed and active, with FP16 scRGB fallback. If display metadata cannot be queried, the saver uses the nominal SDR target. The preview always uses the virtual SDR target. Source-declared HDR shaders are mapped by the host for either destination. Older INI profiles are intentionally not migrated; reopen `/c` and select the shader once. Invalid settings fall back to defaults in memory; the file is untouched until settings are explicitly saved. The built-in dim animation is not a burn-in guarantee. Prefer display standby for an unattended OLED, and do not leave a bright static custom shader on one.

## Coordination and exit

The fullscreen saver holds `Local\ShaderWall.FullscreenSaver.v1` from before renderer creation until teardown. The wallpaper workload path checks that mutex at most every 250 ms and suspends drawing while it is held. The mutex is session-local, is released by Windows if the process dies, and is not held for preview or configuration. There is no handshake that waits for already-submitted wallpaper frames.

Dismissal follows input that reaches the saver: the pointer moving past a 4 px threshold from where it sat when the saver appeared, or a key, button or wheel message to one of its windows, plus losing the foreground. Pointer movement while the first frame compiles is not a dismissal, so a slow first shader cannot make the saver fail to appear. Windows' last-input timestamp is deliberately not consulted, because cursor bookkeeping elsewhere in a session can rewrite it many times a second without producing any input event; a saver that trusted it would close on its first frame while showing nothing. That same bookkeeping also keeps the session from going idle, so Windows may never start the saver by itself.

The saver also exits on display topology change, suspension or display-off notification, and rendering errors. It does not restart Explorer, change power settings, block sleep, lock or unlock the session, capture the desktop or simulate input.

## Validation

`validate_saver.cmd` runs the portable policy tests, builds a test-only `.scr` that ignores the real profile, and exercises `/p` with an application-owned hidden parent window: creation, resize and teardown, plus rejection of a malformed preview invocation. It does not launch fullscreen, open the configuration dialog, inject input, write the registry or modify the real profile.

Supervised checks: `/c` fields and save, `/p` inside the Windows preview control, `/s` on the real desktop with input exit, secure-desktop resume, display power transitions, and correct suspension of a running wallpaper. Record any wallpaper frame that appears behind the saver.

## References

- [src/saver.cpp](../src/saver.cpp)
- [src/saver_policy.h](../src/saver_policy.h)
- [src/saver_coord.h](../src/saver_coord.h)
- [validate_saver.cmd](../validate_saver.cmd)
- [docs/PERFORMANCE.md](PERFORMANCE.md)
- [docs/RELEASE-GATES.md](RELEASE-GATES.md)

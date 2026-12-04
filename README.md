# ShaderWall 0.5 candidate — persistent settings and desktop recovery

Based on the distributed 0.4-HDR source, with the reported Codex 0.4 package-path fix reconstructed in `shader_source.h`. Codex has validated the 0.4 and HDR rendering paths on Windows; this new candidate has not been built or executed on Windows. See `README-0.4-HDR.md`, `README-0.4.md`, `README-0.3.md` and `README-0.2.md` for inherited features. Their historical validation status and commands describe their own versions, not this candidate.

## Build and usage

Run `build.cmd` from the x64 Native Tools Command Prompt. There are no new third-party runtime dependencies.

```bat
ShaderWall.exe --list
ShaderWall.exe --monitor 1 --hdr --fps 20 --scale 0.5 --save-settings
ShaderWall.exe --print-settings
ShaderWall.exe
```

Use the index reported by `--list`, not the number in DISPLAY1/DISPLAY2. Verify the actual monitor first; `--hdr-info --monitor N` reports HDR state. Saving settings exits without starting the renderer. HDR must be enabled in Windows when the HDR wallpaper is actually started. `--save-settings` checks that the shader file exists and is a supported input type, not that it compiles or matches HDR mode. It does not require HDR to be currently active.

### Settings file

Default: `%LOCALAPPDATA%\ShaderWall\settings.ini`. It is read automatically if present and only written by explicit `--save-settings`. No registry, installer, autostart, network, or service changes. `--config FILE` chooses a separate profile; a missing explicit profile is an error except when creating it with `--save-settings`. `--no-config` uses built-in defaults and CLI overrides only. `--print-settings` prints effective settings without starting the renderer or writing a file. Command-line settings take precedence; they are not persisted without `--save-settings`. Benchmark parameters, preview, duration and statistics are transient. To compare precisely with earlier versions, pass `--no-config --no-recovery` as appropriate.

The format is strict versioned UTF-8 key=value, not general TOML/INI. No escaping/quoting or inline comments; lines beginning with `#` and blank lines are allowed. Whitespace in shader paths is literal. Duplicate keys, unknown keys, malformed UTF-8, bad ranges and unknown versions are rejected. The maximum file size is 64 KiB. Saving writes a new unique sibling temporary file, flushes it, then replaces the destination with `MoveFileExW`. Failed replacement must retain the previous file. No automatic rewrite or reset of malformed settings; use `--no-config` to start with defaults.

Example:

```ini
version=1
shader=
monitor=primary
fps=20
scale=0.5
hdr=false
pause=true
recovery=true
```

An empty shader value selects the SDR or HDR built-in relative to the executable. Explicit CLI shader paths resolve relative to the current directory; manually written relative settings paths resolve relative to the settings file. Saving an explicit shader records its absolute path. Saving the built-in default leaves it empty. `--hdr` / `--sdr`, `--pause` / `--no-pause`, and `--recover` / `--no-recovery` are explicit overrides.

The monitor value is `primary` (follow current primary) or an OS-provided monitor device interface path, captured by `--monitor N --save-settings`. Numeric indices are not stored. This avoids selecting a different screen after ordinary re-enumeration. The interface path is not a permanent physical serial number: changing GPU ports, drivers or docking configuration may change it. Missing or ambiguous saved monitor at startup is an explicit failure, not an automatic fallback. Use `--list` and select the intended monitor again. A cloned view with ambiguous identity cannot be pinned. Settings support one selected display per process, not a multi-monitor profile manager.

## Recovery behavior

Enabled by default for normal wallpaper and live stats. Disabled for preview and benchmarks (a topology change must invalidate/interrupt a benchmark rather than mix measurement conditions). `--no-recovery` retains the stop-on-change policy. The initial renderer still fails fast on invalid input, unavailable selected monitor or HDR disabled. Initial host discovery can retry if the desktop host is absent.

Recovery triggers: `TaskbarCreated`, `WM_DISPLAYCHANGE`, missing or changed desktop host/window, incorrect icon-relative z-order, loss of HDR on the selected screen, and recoverable D3D11 device removal/reset/access loss. Host and device checks are limited to 250 ms intervals; HDR checks are at 2 s intervals while awake/unlocked. Use of the registered shell message is documented by Microsoft; Progman/WorkerW embedding itself remains an undocumented, version-dependent technique. Validate the host and its owning process, and verify raised-desktop icon ordering before/after showing our window. Never fall back to an overlay or bring it to the foreground.

On recovery, hide the old window if still owned, release renderer/telemetry, destroy our window if still owned, and wait on messages/stop event. Do not recreate while locked or asleep. Re-enumerate displays, resolve the saved selector, verify HDR if requested, discover the desktop host, recreate geometry/device/swapchain, reload the last successfully loaded shader/package, and show only if the attachment is still safe. Animation time and feedback state reset; these are GPU resources, not persistent session state. A valid hot reload replaces the retained source/bytecode; failed reload leaves the prior shader active. No fallback to SDR or a different pinned monitor. No catch-up frames. Live stats start a new window of measurements. Benchmark reports stay partial on interruption.

Retries: eight attempts with waits of 1, 2, 4, 8, 8, 8, 8, 8 seconds (47 seconds total waits, excluding attachment work and time paused for lock/display-off). Retry budget resets after 30 seconds of healthy attachment. Exhaustion exits nonzero; cancellation remains supported. Device-hung or other non-recoverable device reasons detected in the running renderer stop rather than repeatedly restart that GPU workload. No attempt to restart Explorer, change modes, force focus, or toggle HDR. Actual Windows recovery has yet to be tested; no claim that all shell variants are supported.

## Validation

Portable tests: `settings_test.cpp` 53 assertions, Clang C++17 `-Wall -Wextra -Werror`, ASan/UBSan. Python unittest discovery: 63 discovered, 57 pass and 6 Windows-only settings tests skipped (discovery includes inherited compiler cases imported by HDR/package tests). Existing pacing, metrics, package parsing/scheduling, HDR mode and report fixtures pass. Compiler tests use mock tool outputs; Windows rendering validation remains outstanding.

### Codex handoff

1. Preserve the validated 0.4-HDR tree/binary. Compare `shader_source.h` against Codex's actual fix: this candidate reconstructs the reported behavior, not a byte-identical claim. Keep the changes minimal.
2. Build at `/W4`, run `validate_settings.cmd`. It builds and tests portable settings policy, isolated CLI profile creation/overrides/Unicode/relative paths/blocked atomic replacement, and private hidden-window notifications/order/wait/cancel checks. These tests never restart the shell or create a visible wallpaper. Verify settings files are not modified by ordinary overrides or rejected saves, and the default LocalAppData path is correct. Ensure no changes to the user's actual saved settings (use temporary profiles or `--no-config`).
3. Run `validate_glsl.cmd`, `validate_graph.cmd`, `validate_hdr.cmd` (HDR tests only when appropriate). Verify missing/directory/oversize package diagnostics. Use application-owned render targets, not desktop capture. Preserve the previous GPU/benchmark behavior.
4. Verify monitor selection via `--list`, `--print-settings --monitor N` and an isolated config. Dell and EVE must resolve correctly, not by ordinal. Missing pinned ID must refuse to start. Check default primary mode separately.
5. Only with explicit user permission and supervision: run a bounded wallpaper, have the user perform Explorer restart or display configuration changes, verify correct reattachment, icon-relative ordering, no focus theft, no duplicate windows or orphan process; test HDR loss/restoration and monitor unplug/replug if appropriate. Test a corrupt shader edit followed by recovery: prior valid shader retained; multipass feedback resets. Verify retries and clean Ctrl+C during backoff. Do not simulate by forcibly restarting Explorer or locking/toggling the display on the user's active desktop. The hidden-window tests establish notification plumbing only, not end-to-end shell recovery.
6. Compare normal single-pass and HDR pacing/timing with `--no-config` against the 0.4-HDR baseline. Record any overhead of host/device polling and retained shader/package memory. Benchmark interruption must not silently resume or merge conditions. No power claims from noisy readings. Physical HDR remains unverified.

References: Microsoft [EnumDisplayDevicesW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enumdisplaydevicesw), [The Taskbar](https://learn.microsoft.com/en-us/windows/win32/shell/taskbar).

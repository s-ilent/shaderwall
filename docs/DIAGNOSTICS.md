# Diagnostics

Each display tab has a collapsible Diagnostics panel and General has System diagnostics. Both read a local snapshot published by a running multi-output engine for the same profile. Select the display to see its charts.

## Data

| Series | Definition |
|---|---|
| Presentation rate | Present calls that returned without error in the last interval, not display refresh rate. |
| Target rate | Configured FPS, or the adaptive target while one is active. |
| GPU mean and peak | Accepted aggregate GPU timestamp samples. |
| Draw-start interval mean and peak | Time between draw starts, excluding observed pause transitions, shader changes and first frames. |
| Suspension strip | Sampled pause state and reason, not an exact state trace. |

The editor keeps up to 120 one-second samples per output for at most 16 outputs: two minutes of history. A gap means missing data, not zero. A retained static frame genuinely reports zero presents per second. History is process-local and resets when the engine PID or creation time changes. Clear history is available.

Presentation rate, GPU timing and draw-start intervals answer different questions. GPU timing excludes presentation and desktop composition. Neither a mean nor a peak is a percentile, and none of these values supports a GPU utilisation or power claim.

## Transport

The engine publishes once per second through a versioned bounded shared-memory mapping, guarded by a profile-scoped named mutex with zero-timeout acquisition. The engine never waits for a reader. A snapshot older than five seconds is treated as stale; a missing or stale snapshot does not prove the engine is stopped. Only eligible multi-output sessions publish. The transport is not an authenticated cross-user IPC protocol, writes no files and keeps no permanent history.

Match engine and editor binaries: the structured v2 mapping carries both the original text snapshot and typed metrics, and older v1-only builds cannot read it.

## GPU timing on demand

The timing toggle requests aggregate GPU timing and CPU draw-start intervals once per second. The engine polls an auto-reset heartbeat in its existing housekeeping at most every 250 ms. The lease expires 3.5 seconds after the last renewal, so minimising the editor, changing page, disabling the toggle or closing it stops collection.

If adaptive timing is already active, the existing timestamp ring is reused. Otherwise an aggregate-only ring is created for active animated outputs and released after expiry. No new shader draws or per-pass queries are requested, and static or paused outputs are not made to render. A failed query allocation is not retried until a new lease or a successful shader change. The publisher still runs when no editor is attached; the extra bounded payload and heartbeat check cost CPU, which has not been measured.

## Validation

`validate_editor.cmd` runs the portable diagnostic tests and a hidden WARP draw test, including the structured mapping and heartbeat lifecycle. `validate_multi.cmd` collects one aggregate GPU result on a private offscreen surface, checks that no per-pass queries exist, releases diagnostic-only timing and confirms that adaptive timing survives.

Supervised checks during a dual-monitor run: animated and static outputs, pause and resume, missing data during a renderer switch, GPU samples appearing only while Diagnostics is open, expiry after the lease, stable rates across restart, and no extra presents while the editor is closed.

## References

- [src/diagnostic_model.h](../src/diagnostic_model.h)
- [src/diagnostic_imgui.h](../src/diagnostic_imgui.h)
- [src/diagnostics_win.h](../src/diagnostics_win.h)
- [validate_editor.cmd](../validate_editor.cmd)
- [validate_multi.cmd](../validate_multi.cmd)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

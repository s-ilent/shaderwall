# Visibility and recognition

ShaderWall suspends wallpaper output for two independent reasons: a recognised game or GPU workload is running, or other windows cover the output. Both signals are ORed with the optional fullscreen and process rules.

## Steam recognition

With `pause_gpu=true`, the engine reads the user's Steam installation and library manifests without launching Steam, contacting Steam or reading account data.

| Input | Use |
|---|---|
| `SteamPath` and 32/64-bit `InstallPath` registry values | Locate the client and libraries. |
| `steamapps/libraryfolders.vdf` | Enumerate libraries, including the legacy `config/libraryfolders.vdf` location. |
| `appmanifest_<appid>.acf` | Installed state, app ID and a single safe `installdir` component. |
| `appcache/appinfo.vdf` or `appcache/appinfo/appinfo_XX.vdf` | Classify the app type locally. |

Only explicit **Game** and **Demo** types grant Steam suspension. Missing, conflicting, prerelease, unrecognised or malformed metadata falls back to the WDDM workload policy. Shards take precedence over the monolithic cache and are selected by app-ID hash. The inventory is bounded, cached in memory, refreshed about every two minutes and never uploaded or persisted. Only fixed drives are considered.

A low-priority worker enumerates same-session processes every two seconds while the inventory has roots, and every 30 seconds otherwise. It opens each process with `PROCESS_QUERY_LIMITED_INFORMATION`, resolves the executable path and compares normalised paths at component boundaries, case-insensitively. A match persists while that process exists, even if it is minimised. A failed snapshot keeps the last result for up to ten seconds. During inventory refresh, cancellation is checked between manifest entries.

Limits:

- A confirmed game directory can also contain editors, servers or helpers that match.
- Missing or unsupported app metadata means lightweight games can be missed; WDDM remains available.
- Games outside recognised install directories, other launchers, inaccessible processes, drive aliases, junctions, detached drives and newly installed titles before the next refresh can be missed.
- Fixed-drive filtering does not prove a reparse target is local, and disk I/O can delay worker shutdown.
- Recognition accuracy and overhead have not been measured.

Steam's VDF layout is not a contractual API.

## Window coverage

Normal wallpaper rendering computes the exact union of clipped candidate window rectangles against each monitor's work area and pauses at 99% coverage. Overlapping windows are not double counted; negative coordinates and disjoint windows are supported. Every contributing window must be above the wallpaper host in a bounded Z-order snapshot. A missing host, incomplete snapshot or uncertain bounds cannot establish coverage.

Excluded from coverage are invisible, minimised, cloaked, layered, transparent-style, tool, no-redirection-bitmap, custom-region, shell and same-process windows. Normal rectangles are inset by two pixels, and the taskbar is excluded through the work area. Snapshot and per-monitor union results are cached for 250 ms and shared across outputs.

This is a conservative heuristic, not pixel-exact DWM visibility: a normal window may contain transparent compositor content, and rounded corners or alpha are unknown. Benchmarks retain the older foreground-only rule.

## Validation

`validate_performance.cmd` covers the portable visibility policy, same-session enumeration with its own executable, negative-coordinate geometry, real WDDM samples, current-process exclusion and sampler cancellation. The Steam and occlusion paths use synthetic fixtures for malformed and conflicting metadata.

Supervised checks: run a real Steam title and a non-Steam workload, confirm suspension and resume timing, and record false positives and misses. Move, overlap and minimise windows over one output and confirm the 99% rule. Do not manufacture game load or manipulate focus in automated tests.

## References

- [src/steam_policy.h](../src/steam_policy.h)
- [src/steam_appinfo.h](../src/steam_appinfo.h)
- [src/steam_win.h](../src/steam_win.h)
- [src/occlusion_policy.h](../src/occlusion_policy.h)
- [src/occlusion_win.h](../src/occlusion_win.h)
- [validate_performance.cmd](../validate_performance.cmd)
- [docs/PERFORMANCE.md](PERFORMANCE.md)
- [SteamAppInfo format notes](https://github.com/xPaw/SteamAppInfo)

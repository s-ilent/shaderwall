# Windows release gates

Private engineering candidate. Do not mark 1.0 or publish from this tree merely because it builds.
No license has been selected by the owner; public redistribution terms, project name and optional
code-signing decision remain open. No installer, updater, startup writes, or telemetry upload.

## A. Automated, noninteractive

From an x64 MSVC Native Tools prompt with Windows SDK, Python 3.11+, glslangValidator,
SPIRV-Cross and FXC available, run from this directory:

```bat
validate_release.cmd ..\ShaderWall-release-validation-001
```

Output must not exist and must be outside source tree. The runner copies allowlisted sources,
uses a temporary LOCALAPPDATA environment for compiler caches, explicit isolated settings paths or --no-config, and logs every command. Windows known-folder APIs are not redirected by that environment variable. It builds and
runs all nine existing validators, pacing/metrics/report regression checks, compiles six supported original corpus inputs (10 pixel shader
passes), checks one unsupported audio input, creates the compiled pixel shaders on WARP without
rendering, verifies --version and stages both distribution ZIP variants. It launches the extracted renderer
only for version/list/print-settings commands, and runs the extracted editor’s hidden self-test. Existing validators use private windows and off-screen resources;
no desktop capture or shell modification. `gate.json`, `source-hashes.json`, console logs and the
corpus report preserve results. If a validator fails, retain the output and fix narrowly; rerun into
another new directory. No automatic approval of public release.

Manual packaging from a successful x64 build:

```bat
python tools\release_pack.py create --out ..\ShaderWall-0.6.1-rc1-win-x64.zip
python tools\release_pack.py create --with-import-tools --out ..\ShaderWall-0.6.1-rc1-win-x64-import.zip
python tools\release_pack.py verify ..\ShaderWall-0.6.1-rc1-win-x64.zip
```

Packaging checks PE32+ x64 and console/GUI subsystem, normal import table and rejects obvious
mandatory compiler/vendor/dynamic CRT DLLs. It uses allowlisted source files, fixed archive member
ordering/timestamps, SHA-256 member digests and a candidate-only manifest. It is not an Authenticode
verification, complete dependency scanner (delay-loaded/system-transitive imports not covered),
security audit, or proof that binaries were built from the matching sources. Build fresh in gate
or record exact build hashes. Identical archive inputs yield deterministic ZIPs with the same
Python/zlib implementation; no claim that MSVC binaries are bit-reproducible. Verify does not
authenticate an untrusted archive or signer. Never publish synthetic PE test fixtures.

## B. User-supervised compatibility (separate authorization)

| Gate | Acceptance |
|---|---|
| Single/multi desktop | Icons, clicks, Win+D, taskbar, z-order correct; no focus theft |
| Mixed HDR/SDR | Separate Dell/Spectrum images, intended refresh rates, no SDR fallback |
| Two graphs / graph+single | No feedback/state leakage; independent pause and reload |
| Tray | Pause/resume, edit/reload, quit, duplicate instance rejection |
| Recovery | Explorer restart, monitor disconnect/reconnect, DPI/topology, HDR loss/restore |
| Sleep/lock | No rendering while off or locked, resume correctly, no catch-up |
| Autostart | Explicit install, status, sign-in and removal; preserve existing startup settings |
| Hardware | At least another Windows build and GPU vendor before broad compatibility claims |
| Power | Quiet desktop baseline, repeated brackets, noise and per-output workload recorded |
| Visual HDR | User observation; instrument for measured physical luminance/gamut |

Never perform B automatically. No forced topmost windows, foreground stealing, display setting
changes, screen capture, shell restart, session lock or startup writes without separate permission.

## C. Distribution readiness

- Exact corrected 0.6 sources integrated, all product fixes reviewed; compare hashes.
- Run real extracted ZIP from unrelated working directory on clean Windows profile, no compiler
  tools or Visual Studio on PATH; HLSL and known-good prepared DXBC/SWP run with permission.
- Verify binaries, version resources, startup launcher, portable removal instructions.
- Run corpus on real local shaders with rights to use them; no shader redistribution without license.
- Decide owner/license, signing, release channel, third-party notice requirements before public release.
- Spanning, automatic resolution adaptation, and a GPU-wide budget allocator are deferred. Static scheduling, screensaver and FPS budgets require their own runtime gates.
- Record explicit user approval to publish; otherwise this remains a private candidate.

## Screensaver addition

`validate_saver.cmd` is included in the noninteractive gate. Fullscreen, configuration dialog, real idle launch, secure resume, display power and wallpaper coexistence remain supervised gates. See SCREENSAVER.md.

## Static scheduling

Run `validate_static.cmd` and the existing real compiler/ABI checks. Manually test retained presentation and reload transitions with the user's permission; see STATIC-SHADERS.md. The static validation does not attach to the desktop.

## Game-aware performance

`validate_performance.cmd` checks portable policy, current-session process enumeration, fullscreen geometry and aggregate-only graph timing on an off-screen hardware target. The release gate runs it after `validate_graph.cmd`. Real gameplay, pause/resume, Alt+Tab, retained frames and effective adaptive cadence are supervised gates; see PERFORMANCE.md.

### 0.10 editor gates

Fetch the pinned Dear ImGui dependency before running the full release gate.
Automated: portable profile tests and hidden WARP ImGui backend draw/readback,
including extracted distribution. Supervised: open editor through tray, select
physical monitors, migrate a v1 profile, save/reload temporary profiles, reject
external file edits, check live FPS/budget acknowledgement and no graph reset,
reject structural changes until restart, preview selected SDR/HDR shader, resize
and move across mixed DPI displays. Autostart registration remains permission-
gated. Do not use the user's real profile for automated tests.

# Release gates

ShaderWall is a source release. There is no installer, updater, code signing or telemetry upload. It is licensed under GPL-3.0-only; see `LICENSE`.

## Automated gate

Run with Zig 0.17.1, Python 3.11, glslangValidator and SPIRV-Cross on `PATH`. HLSL
compiles through the shipped `ShaderWallCompile.exe` and `d3dcompiler_47.dll`, so no
fxc or Windows SDK is required. `verify --quick` and `--full` also need Visual Studio's MSVC and LLVM 23.1.5 for the syntax and clang-tidy stages.

```bat
verify.cmd --quick
verify.cmd --full
verify.cmd --audit
```

`--full` builds the binaries and then runs `validate_release.cmd NEW_OUTPUT_DIRECTORY`, which calls `tools/release_gate.py`. The output directory must not exist and must be outside the source tree. The runner copies allowlisted sources, builds in an isolated tree and records every command, `gate.json`, source hashes and console logs.

The build tree and the Zig caches live in a persistent workspace, `%TEMP%\shaderwall-gate-workspace` by default, overridable with `--workspace`. The workspace's `source` tree is deleted and re-copied from the working tree on every run, so no stale source, `.exe`, `.obj`, report or config artefact survives; only the content-keyed compiler caches outside it persist. That takes an unchanged gate run from a full cold build to a near no-op. `set SHADERWALL_GATE_WORKSPACE` to relocate it.

Pass `--cold` to `tools/release_gate.py` (or run it through `validate_release.cmd` with the flags appended) for a pre-publish run that must prove a from-scratch build. `gate.json` records `cache.reused` and `cache.cold` so a cached run is never mistaken for a cold one.

The gate runs nine validators, then the Python suites and packaging checks:

| Validator | Coverage |
|---|---|
| `validate_settings.cmd` | Settings parsing and CLI, recovery policy, native recovery paths. |
| `validate_glsl.cmd` | GLSL and JSON translation, ABI reflection, package equivalence. |
| `validate_graph.cmd` | Graph packing, package parsing and graph ABI readback. |
| `validate_hdr.cmd` | HDR shader ABI, FP16 swapchain construction and HDR package fixtures. |
| `validate_multi.cmd` | Profile policy, resolution policy, hidden composition surfaces, enumeration and autostart status. |
| `validate_saver.cmd` | Screensaver policy and the `/p` preview path with a private parent window. |
| `validate_static.cmd` | Static classification through D3D reflection, including a feedback graph. |
| `validate_performance.cmd` | Workload and visibility policy, process enumeration, aggregate timing. |
| `validate_editor.cmd` | Editor models, layout, appearance, gallery, diagnostics, the portable component layer, real ImGui draw/readback on WARP and a repeated page export that must be identical. |

After the validators the gate compiles the compatibility corpus, creates pixel shaders on WARP without drawing, checks `--version`, creates both distribution ZIPs, verifies the archives and re-checks the extracted binaries with `--self-test`, `--list`, `--multi --list` and `--print-settings`.

The gate creates no visible wallpaper windows, captures no desktop, changes no display settings and writes no startup entry. It does not establish visual correctness: it cannot detect a wrong constant, a mis-ordered composition call or a shader that renders nothing.

## Packaging

Stage the portable trees from a successful x64 build, then archive them:

```bat
python tools\stage.py --variant runtime
python tools\stage.py --variant import
python tools\release_pack.py create --stage dist\ShaderWall-<version>-win-x64 --out dist\ShaderWall-<version>-win-x64.zip
python tools\release_pack.py create --stage dist\ShaderWall-<version>-win-x64-import --out dist\ShaderWall-<version>-win-x64-import.zip
python tools\release_pack.py verify dist\ShaderWall-<version>-win-x64.zip
```

Each archive carries one top-level `ShaderWall-<version>-win-x64[-import]` folder. The verifier still accepts the older flat schema-1 archives. Packaging checks PE32+ x64 and the console/GUI subsystem, a normal import table, and rejects mandatory compiler or vendor runtime DLLs. UCRT API sets are accepted because they are part of Windows 10 and later. It uses an allowlist, fixed archive member ordering and timestamps, SHA-256 member digests and a version manifest. It is not an Authenticode check, a complete dependency scan (delay-loaded and system-transitive imports are not covered), a security audit or proof that the binaries were built from the matching sources. Identical inputs produce deterministic ZIPs with the same Python/zlib implementation. The same Zig version and target produced byte-identical binaries on Windows and Linux hosts in testing.

## Supervised desktop gates

These require a person at the machine and are not part of the automated gate.

| Gate | Acceptance |
|---|---|
| Single and multi desktop | Icons, clicks, Win+D, taskbar and z-order correct; no focus theft. |
| Mixed HDR/SDR | Separate images on HDR and SDR outputs, intended refresh rates, no SDR fallback. |
| Graphs | Two graphs or graph plus single-pass without feedback or state leakage; independent pause and reload. |
| Tray | Pause and resume, edit, reload, retry, quit, duplicate-instance rejection. |
| Recovery | Explorer restart, monitor disconnect and reconnect, DPI and topology changes, HDR loss and restore. |
| Sleep and lock | No rendering while off or locked, correct resume, no catch-up burst. |
| Autostart | Explicit install, status, sign-in and removal; preserve the previous startup value. |
| Hardware | Another Windows build and another GPU vendor before making broad compatibility claims. |
| Power | Quiet desktop baseline, repeated brackets, per-output workload recorded. |
| Visual HDR | User observation; physical luminance and gamut need instrumentation. |

Never perform these automatically. Do not force topmost windows, steal foreground focus, change display settings, capture the screen, restart Explorer, lock the session or write startup values without explicit permission.

## Feature gates

| Feature | Supervised checks |
|---|---|
| Screensaver | `/c` dialog, `/p` in the real preview control, `/s` for fullscreen and mouse or keyboard exit, secure desktop resume, display power, OLED suitability. The saver holds a session-local mutex; verify that wallpaper drawing suspends for its lifetime. |
| Static scheduling | Retained presentation across reload, failed reload, pause and occlusion; `--continuous` comparison. |
| Performance | Real game and GPU workload suspension, pause and resume across Alt+Tab, adaptive FPS and scale, shared adapter budget distribution, no frame bursts. |
| Editor | Open from the tray, one tab per display, save and reload, rejected external edits, live changes, structural-change refusal, preview of SDR and HDR shaders, mixed-DPI resize. |

## Distribution readiness

- Decide signing, release channel and third-party notice requirements before any public release.
- Publish corresponding source with every binary release, as GPL-3.0 requires. A GitHub release created from the tagged commit supplies source archives beside the ZIPs.
- Run the extracted ZIP from an unrelated directory on a clean Windows profile without compiler tools on `PATH`.
- Verify binaries, version resources, the startup launcher and portable removal steps.
- Run the corpus on local shaders with rights to use them; do not redistribute third-party shaders without a licence.
- Record explicit owner approval to publish. Without it, this remains a source tree, not a release.

Spanning one image across monitors remains unimplemented. Adaptive resolution and the shared adapter budget are implemented but need their supervised gates before broad claims.

## References

- [verify.cmd](../verify.cmd)
- [validate_release.cmd](../validate_release.cmd)
- [tools/release_gate.py](../tools/release_gate.py)
- [tools/release_pack.py](../tools/release_pack.py)
- [AGENTS.md](../AGENTS.md)
- [docs/CODE-QUALITY.md](CODE-QUALITY.md)
- [docs/SCREENSAVER.md](SCREENSAVER.md)
- [docs/STATIC-SHADERS.md](STATIC-SHADERS.md)
- [docs/PERFORMANCE.md](PERFORMANCE.md)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

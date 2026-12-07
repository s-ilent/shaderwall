# D3D12 migration — candidate deployment and final acceptance

Observed branch head at start of phase 9: `e9deb0ac4e1f1263d7e7a1e8be9aa60af666db99`.
Phase 6 is integrated; signed DXIL PSO creation passed WARP and RTX 3090 Ti per
Codex's commit report. Do not treat this as proof of presentation or release
readiness. Phase 7A/7B and phase 8 need their native integration and gates.

## Decision

Keep D3D11 as the default product and release package. Offer the complete D3D12
DXBC and DXIL application sets as separately named **candidate** archives. No
runtime API switch, automatic fallback on a shader failure, or silent SM6-to-SM5
fallback. A changed backend is a deployment decision, not a shader setting.
No persistent supervisor, extra resident threads, installer changes or registry
writes are introduced. Candidate selection is explicit and reversible.

The candidate contains canonical names (`ShaderWall.exe`, `ShaderWall.scr`,
`ShaderWallSettings.exe`, `ShaderWallStartup.exe`) so the existing startup,
tray, preview and settings event paths still work. The selected experimental
engine/editor/saver binaries are copied without modification under those names.
A small runtime filename policy makes experimental editor/saver sibling launches
use canonical siblings when deployed this way; development filenames still select
the matching experimental siblings. The stock startup launcher is unchanged.

The existing release packager is unmodified. `candidate_pack.py` deliberately
requires a verified schema-2 D3D11 *runtime* ZIP from the same clean build commit
as its base and rollback artifact. The candidate differs in exactly the three
application executables, plus the four pinned DXC runtime files for DXIL. Existing
assets, catalogue, documents, notices and startup launcher are byte-identical.
It verifies PE architecture/subsystems/imports through the existing release gate,
requires a D3D12 import in each replacement executable, rejects normal DXC DLL
imports, verifies every candidate file hash and the rollback ZIP hash, refuses
unexpected files, and publishes a deterministic ZIP only after verification.
The manifest is an integrity inventory, not a digital signature or proof of
binary provenance; keep trusted copies of archives and build evidence.

DXIL packaging additionally requires the original pinned Microsoft archive.
It verifies its SHA-256 against `fetch_dxc.py` and compares the installed DLLs and
combined notices against the actual upstream archive, not merely the local
provisioning manifest. No network access during packaging. Keep the verified
archive for later verification. Normal static imports do not establish that all
runtime DLL dependencies are available; test on clean supported Windows installs.

## Integration

Integrate all preceding phases semantically, preserving native fixes. In the
worktree, after phase 7B (including the controller generator) and phase 8:

```bat
git apply --check PATH\shaderwall-d3d12-stage9.patch
git apply PATH\shaderwall-d3d12-stage9.patch
python tools\deployment_integrate.py > build\deployment.patch
git apply --check build\deployment.patch
git apply build\deployment.patch
python tests\test_candidate_pack.py
```

Use CMD or explicitly UTF-8/no-BOM output in PowerShell. If anchors changed,
reconcile manually; generator fails without emitting a partial diff. Check the
canonical saver/Settings launch expressions and all three executable names.
Build in Release from one clean tree with all experimental options enabled:

```bat
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true -Dimgui=true -Dd3d12-probe=true -Dd3d12-experiment=true -Ddxc-experiment=true -Dd3d12-consumers=true -Dd3d12-native-editor=true
build\validation\deployment_names_test.exe
build\bin\ShaderWallD3D12.exe --backend-check
build\bin\ShaderWallD3D12DXC.exe --backend-check
```

`--backend-check` is an explicit process-only preflight, evaluated before config
or multi-output dispatch. It enumerates all attached DXGI adapters, creates a
D3D12 FL11.0 device on each, rejects software/unsupported adapters and no attached
outputs. DXIL additionally instantiates the local DXC runtime, compiles and validates
a tiny SM6.0 shader, and checks SM6.0 support on every attached adapter. It does not
create a swapchain/queue, check the desktop host or exercise actual PSO creation.
A successful result is a prerequisite, not a proof of presentation correctness.
Do not interpret a failure as permission to silently substitute WARP or DXBC.

Use the normal `stage.py` and `release_pack.py` to produce the D3D11 rollback ZIP.
Supply the actual stage path from the command output. Preserve the exact original
Microsoft archive (`fetch_dxc.py --archive ...` rather than discarding it).

```bat
python tools\stage.py --variant runtime
python tools\release_pack.py create --stage dist\ShaderWall-VERSION-win-x64 --out dist\ShaderWall-VERSION-win-x64.zip --variant runtime
python tools\release_pack.py verify dist\ShaderWall-VERSION-win-x64.zip
python tools\candidate_pack.py create --base dist\ShaderWall-VERSION-win-x64.zip --build build\bin --backend d3d12-dxbc --out dist\ShaderWall-VERSION-d3d12-dxbc-candidate.zip
python tools\candidate_pack.py create --base dist\ShaderWall-VERSION-win-x64.zip --build build\bin --backend d3d12-dxil --dxc-archive PATH\dxc_2026_02_20.zip --out dist\ShaderWall-VERSION-d3d12-dxil-candidate.zip
python tools\candidate_pack.py verify --base dist\ShaderWall-VERSION-win-x64.zip --candidate dist\ShaderWall-VERSION-d3d12-dxil-candidate.zip --dxc-archive PATH\dxc_2026_02_20.zip
```

Candidate packager uses an exclusive hard-link publication in the output directory;
use a filesystem supporting hard links (e.g. NTFS). It never overwrites archives.

## Native acceptance gates (all before promotion)

1. **Integration:** preserve the branch's native fixes and all D3D11 regressions.
   Run `verify --quick` before each commit and `verify --full` at completion.
   No main merge until explicit approval. Record exact SHAs, commands, adapter
   identities, driver/OS and all failures/skips. Don't equate a portable test with
   a Windows build or GPU execution.
2. **API correctness:** WARP and hardware, ordinary D3D12 debug layer and GBPV
   genuinely enabled before device creation. Zero unexplained warning/error/
   corruption messages through teardown. Run the existing foundation, LUT,
   graph, timing, adapter sharing, DXC, and editor validators. Keep skips visible.
   Exercise all feedback formats and odd-dimensional/sRGB/cube mip cases, invalid
   source and metadata, resource lifetime on failed submission, device loss and
   PQ-to-scRGB fallback. Don't claim fault cases if they cannot be forced.
3. **Actual desktop:** visible preview and wallpaper modes; static retention,
   20 Hz cadence, coverage/game pause, no catch-up, session lock/display off,
   explorer recovery, live parameter and exposure changes, invalid shader rollback,
   monitor hotplug and mixed SDR/HDR displays. Verify physical HDR visually (or
   with a meter); offscreen readback is not a substitute. Verify two monitors
   with different shaders/FPS and same graph independent history. Check adaptive
   FPS/resolution and diagnostic leases while work is in flight.
4. **Application consumers:** native Settings self-tests and PNG exports, compare
   actual layouts and live previews with the D3D11 editor; verify hover stop,
   thumbnail/cache eviction, repeated resize, dynamic font changes, mixed DXBC/
   DXIL library inputs and error reporting. Test full saver and `/p` preview,
   preview of draft settings, exit on input, and normal wallpaper resumption.
   Test DXBC and DXIL variants and ordinary SDR preview of HDR-authored content.
   A new physical HDR editor window is outside this migration.
5. **Performance:** run phase-8 smoke A/B and core ABC without debug validation.
   Confirm actual bytecode identity for A/B. Report GPU time, CPU, working set,
   local VRAM, board power, incremental watts and pacing; evaluate active and
   resident separately. Inspect paired-run variability. No performance claim if
   telemetry is missing or comparison rejected. Multi-monitor, static-latch,
   pause and editor/saver costs need separate measurements. If D3D12 has material
   regressions, keep it opt-in and fix or explicitly accept those regressions.
   SM6-specific optimizations are measurement-driven, separate experiments.
6. **Candidate deployment:** make and verify each ZIP from trusted inputs.
   Extract each into a separate new directory, not over the stable install.
   Run canonical engine `--version` and `--backend-check`; verify backend label
   matches the candidate manifest. Test the canonical engine, tray Settings,
   Settings Start, saver configuration and draft preview; test no mixed sibling
   process names. Check startup launcher in a controlled test; don't enable
   autostart/overwrite real user registry values without explicit approval.
   Validate on clean Windows 10/11 where support is claimed, including a second
   GPU vendor if available. Missing DXC DLL must fail explicitly; not fallback.
   `candidate-unverified` is intentional, not a release promotion flag.
7. **Rollback:** exercise reverting to the verified D3D11 ZIP, including the
   same source-based profile and unchanged library, and measure no loss of user
   data. Test legacy DXBC packages. DXIL-only payloads cannot render in D3D11;
   retain original source or an SM5-compatible version for rollback. Do not
   destructively rewrite metadata or package files to make fallback work.

## Rollback procedure

Exit Settings, screensaver and wallpaper processes normally. Keep a backup of
user settings, original shader sources/packages and the old install. Launch the
verified D3D11 tree using its canonical engine and existing settings; no code
modifies the shared profile schema. Candidate and stable trees share the existing
profile/ownership mutex, so they are alternative deployments, not simultaneous
engines. Use existing autostart/saver registration controls to point at the desired
canonical path if a candidate was deliberately registered. Do not delete the old
installation or caches blindly. If the profile references a DXIL-only shader,
select its SM5-capable original or a known-compatible bundled shader. Do not
silently downgrade the shader compiler during a run.

## Current validation boundary

Portable naming test executed with clang++ warnings-as-errors, ASan and UBSan.
Python packaging/integration tests use synthetic archives, stubbed pre-existing
PE/release-verifier interfaces and fixture controller snippets. They exercise
allowlists, deterministic bytes, rollback preservation, pinned-payload checks,
missing/wrong products, tamper rejection and fail-closed edit anchors. No claim
that the Windows candidate binaries or actual upstream DXC archive were packaged
here. Complete checkout, actual PE import checks, native preflight, full gates,
visible presentation and performance remain Codex-side tasks. This is the last
planned implementation slice, not permission to declare the migration shipped.

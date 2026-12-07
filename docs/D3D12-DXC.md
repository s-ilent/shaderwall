# Stage 6 — DXC / Shader Model 6 comparison experiment

Baseline: `renderer/d3d12` head `ab7257079174c27a50edc3ca49f610692013fb41`
(observed during this stage), plus the incremental stage 3–5 implementation
snapshots. Codex is integrating those patches concurrently. Apply this after
stage 5, reconcile native fixes; do not revert tested fixes to match snapshots.
No production/default renderer change; no merge to main.

## Pin and redistribution

Microsoft DirectXShaderCompiler **v1.9.2602**, Windows x64 release archive:
https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2602

- Asset: `dxc_2026_02_20.zip`, 27,061,312 bytes (official release metadata).
- Official GitHub asset SHA-256:
  `a1e89031421cf3c1fca6627766ab3020ca4f962ac7e2caa7fab2b33a8436151e`.
- No claim that the DLLs themselves have been downloaded or verified here:
  container DNS is unavailable. The archive digest was read from the official
  release API. This is a deliberate reproducible baseline, not a latest-release
  selection or proof that it is the precise executable Codex tested.

Provision once explicitly (Python build-time only), with a local archive or
opt-in download. The script verifies the complete archive before extracting
only the x64 pair, headers, and root redistribution notices. It records actual
SHA-256 of each extracted file, generates a combined notice preserving the
original text, and publishes the directory only after success. The build never
fetches anything. `--verify` rechecks the extracted manifest; run it before
building and verify the installed copies against that manifest before delivery.
Do not use the generated manifest alone as a trust anchor for an arbitrary
archive. The pin is the independently verified archive hash. The loader checks
DLL path identity, not cryptographic hashes at runtime.

```bat
python tools\fetch_dxc.py --download
rem Alternatively:
python tools\fetch_dxc.py --archive C:\path\dxc_2026_02_20.zip
python tools\fetch_dxc.py --verify
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true -Dd3d12-probe=true -Dd3d12-experiment=true -Ddxc-experiment=true
```

The DXC build installs `dxcompiler.dll`, `dxil.dll`, `DXC-NOTICES.txt` and
`DXC-manifest.json` beside the experimental binary and validator executables.
Inspect the actual archive layout and notices, DLL architecture, PE imports,
file versions and hashes in native validation. No `dxc.exe`, SDK compiler,
Developer Mode or experimental shader models are required at runtime. If the
pinned DLLs depend on additional non-system runtime DLLs, report that before
changing the distribution contract. `tools/stage.py`, `release_pack.py` and
normal release gate are deliberately unchanged until the experimental bundle
is validated; do not advertise the DXC executable as a production release.

## Controlled comparison

| Executable | Wallpaper source compiler | Bytecode |
| --- | --- | --- |
| ShaderWall.exe | existing D3DCompile | SM5 DXBC |
| ShaderWallD3D12.exe | existing D3DCompile | SM5 DXBC |
| ShaderWallD3D12DXC.exe | DXC API | SM6.0 DXIL |

The DXC executable shares the same D3D12 renderer/controller, input layouts,
colour wrappers, frame pacing, graph topology and benchmark reporting.
Native HLSL pixel shaders (`main`), graph source passes (`main_ps`) and the
fullscreen vertex shader use DXC. The host-internal LUT compute and mipmap
pixel shaders retain the same SM5 programs, so they are not a second changing
variable in this comparison. Raw DXBC and legacy SWP remain DXBC; GLSL/JSON
import still uses the existing external translation path. No silent retry
with FXC after a DXC error. Explicit `.dxil` input is experimental-only;
use isolated profiles or `--no-config`, do not write DXIL paths into the
ordinary editor's default profile. Raw metadata-dependent inputs remain
rejected without metadata. Production editor/screensaver remain unchanged.

## Runtime, reflection and capabilities

- `dxc_runtime.h`: process-local DLL ownership, absolute executable-relative
  loads, restricted loader search flags, reject a conflicting already-loaded
  module. Load validator before compiler and call its factory explicitly.
  Compiler3 uses UTF-8 source, no include handler, `-HV 2018 -Ges -O3`,
  target SM6.0. No `-Vd`, reflection stripping, native16 or wave rewrite.
  Validate through the pinned external validator; PSO creation is the actual
  acceptance test for signed output. Validator success is not alone proof
  the original binary is signed and accepted by the driver.
- DXIL reflection uses `IDxcContainerReflection` and the DXIL part, retains
  container and blob lifetimes, and returns the existing graph binding facts.
  The validator also reports `IDxcUtils::CreateReflection` with the separate
  `DXC_OUT_REFLECTION` blob as a diagnostic; no reliance on it in runtime.
- DXBC still follows the original D3DReflect path. DXIL checks the pixel stage,
  resource counts, spaces, allowed registers, texture dimensions, CB sizes,
  typed and packed metadata input layouts, exposure member and conservative
  static classification; uses existing `packed_field` and `immutable_range`.
  Some reflection checks are mirrored rather than refactored into a fully
  shared reflection abstraction; parity tests are required before promotion.
  DXIL native CB size need not be padded to the final 16-byte boundary if the
  declared field offsets/widths and host allocation agree. Packed graph
  slots still require whole 16-byte records.
- Per-adapter query for highest SM (fall through unknown enum values), wave
  operations and native 16-bit support. Require SM6.0 for DXC experiment;
  check imported DXIL required flags against capabilities before PSO creation.
  Driver remains authoritative for additional features. No optimization or
  precision conversion is applied automatically. SM6.2/native16 and wave
  optimization comparisons are a later explicit workload, not a default.
- Graph disk cache keeps existing digest algorithm and wrapped-source identity;
  separate `.dxil` extension and compiler archive/entry/target/flags namespace.
  Cached objects must classify as DXIL and validate, otherwise rebuild. It is
  still a disposable cache, not a cryptographic source authentication scheme.
  Production FXC cache identity is unchanged. PSO cache keys already use exact
  bytecode with fixed adapter vertex and root layout.

## Native validation — Codex

First close the stage 3–5 native validation, then build and run stage 6.
The new runtime test covers static/dynamic classification, register-space and
binding rejection, native parameter/exposure reflection, actual SWG graph
compilation, packed parameter reflection, feedback classification, cold and
warm disk-cache accounting and corrupted cache recovery. It exports the
same wrapped magenta probe sources as signed DXIL via the in-process API.

```bat
python tests\dxc_provision_test.py
build\validation\dxc_policy_test.exe
build\validation\dxc_runtime_test.exe --debug --emit build\runtime-dxc
build\validation\dxc_runtime_test.exe --hardware --debug
build\validation\d3d12_probe.exe --debug --gpu-validation --vs build\runtime-dxc.vs.dxil --ps build\runtime-dxc.ps.dxil
build\validation\d3d12_probe.exe --hardware --debug --gpu-validation --vs build\runtime-dxc.vs.dxil --ps build\runtime-dxc.ps.dxil
```

If `DXC_OUT_REFLECTION` or the external validator factory differs on Zig,
report the exact HRESULT/interface and fix with the official pinned API, not
by using `-Vd` or weakening ABI checks. Test missing/wrong DLLs in a copied
isolated executable directory, invalid HLSL rollback, reflection-retained DXIL,
invalid resource/space/array/stage, raw DXBC compatibility, raw DXIL without
metadata, legacy SWP, and actual PSO creation for both DXBC and signed DXIL.
Inspect compiler/validator file hashes and dependency imports, confirm ordinary
D3D11 and DXBC builds remain functional without DXC installed.

Compile the full shipped native HLSL and SWG corpus under FXC and DXC with
identical wrapper math; report all failures by wallpaper/pass. Verify b3/b4
and b7 layout/exposure, static detection and HDR LUT domains; compare per-pass
readback, history, mipmaps, cursor and parameter overrides. Do not silently
fallback to FXC or alter artwork to conceal compiler differences.

Actual app smoke (paths assume build installed the bundled shaders):

```bat
build\bin\ShaderWallD3D12DXC.exe --no-config --shader build\bin\shaders\aurora.hlsl --preview --sdr --fps 20 --scale 0.5 --seconds 10 --d3d12-debug
```

Then run desktop, independent multi-output, SDR/HDR, static retention, graph
and reload validation on the reference hardware with the debug layer and GBV.
Measure all three executables separately with debug instrumentation disabled,
same adapter, shader, resolution, frame cadence, target mode, warmup, phase
length, telemetry settings. Report process CPU, working set, actual present
rate, GPU timestamps, power, VRAM, compiler loading/compile time, cache miss
and hit times. Do not assume lower power or faster shader from DXIL alone.
Check the resident compiler working-set cost separately. Consider releasing
compiler instances/DLLs when not used only after lifetime and timing evidence.

`verify --quick` before each commit, `verify --full` before declaring the unit
complete. Existing debug and release gates remain mandatory. Do not merge main.

## Executed here

- Portable C++ policy test compiled with GCC C++17 warnings-as-errors,
  ASan and UBSan and passed.
- Four Python provisioning tests passed with synthetic fixture archives;
  real archive intentionally rejected as mismatched fixture; missing files,
  extraction allowlist, no overwrite, manifest verification and tamper checks.
- Reran the five previously built portable validators: container classifier,
  CBV layout, frame leases, graph layout (30,809 checks), shared policy: pass.
- Patch applied and round-tripped against the available stage-5 sources and
  exact sparse baseline contexts. Not a full checkout or native build.
- Actual release download failed DNS. Official DLL contents, Windows build,
  reflection, PSO acceptance, graph cache native test, physical presentation
  and comparative performance remain unvalidated. No remote writes here.

# Experimental native root specialization

## Scope

This optimization reduces the root parameters of native/single-pass D3D12 pixel
shaders based on the *compiled bytecode's validated resource bindings*. It does
not change the shader ABI, shader source, DXBC/DXIL bytes, allocation layout,
constant uploads, timing scopes, resource transitions, or graph roots. The
fullscreen vertex shader has no resource bindings. Do not generalize this
optimization to a vertex shader with resource inputs without revisiting the mask.

Authoring baseline: `b56b2b6821e25b15f7b5bafb40fcd7339adc1155`, plus the
previous Root Signature 1.1 implementation. The integration generator requires
that Root 1.1 is already integrated. Dirty uploads may be retained or removed
independently; this patch does not touch their implementation.

## Policy

The existing DXBC validator reports b1/b3/b4/b7 and LUT use. It now also reports
whether b0 was a bound resource. The DXIL inspector similarly records b0. Only
validated resources inform the layout. Do not use source scans, variable-level
usage guesses or static-cadence classification to omit buffers. A reflected
CBV remains bound even when only part of it is used. Validation failures still
reject the shader; there is no fallback from a malformed shader to a permissive
root.

A compact five-bit mask indexes existing NativeLayout blocks, not HLSL register
numbers: bit 0=b0, 1=b1, 2=b3, 3=b4, 4=b7. Root indices are densely assigned in
ascending block order. The LUT table, if present, follows the last CBV, retains
both t8/t9 slots and s8/s9 static samplers, and uses the same GPU heap handle.
The root cost is `2*popcount(mask) + (lut ? 1 : 0)` DWORDs. A resource-free
raw shader uses a zero-parameter root. Wrapped SDR shaders normally retain b7
for exposure and presentation conversion even if the user shader is constant.

Each adapter captures the experiment switch once. Existing full root and LUT
root stay available. A bounded array of 64 slots caches compact signatures
lazily by mask and LUT bit (full roots use the original fields). The existing
PSO cache key now includes that mask and LUT bit. The root version is fixed by
the adapter's existing Root 1.1 policy. The active layout and adapter-owned
root pointer are selected during candidate shader preparation and published only
on successful install; staged reconfiguration transfers both. Graph installs
clear the native state. The recording path walks precomputed block indices,
using the unchanged upload offsets. Replay hits need no root work. Old lists
retain their PSO and LUT exactly as before, while roots remain owned by the
adapter for its entire lifetime. The existing replay PSO identity therefore
also identifies the root layout. No new GPU allocations or per-frame reflection.

Root 1.1 conversion now accepts compact single roots, including empty roots,
while retaining the existing graph structure checks and descriptor/data flags.
The graph root, LUT compute baker, mip generator and UI are unchanged.

The disabled path still uses all five root CBVs. It shares the new cached root
pointer and compact-loop infrastructure (with the full mask), so use the
same executable for off/on comparisons. This stage is not an optimization of
constant uploads or graph descriptor mutation. At most 64 root layouts exist;
lazy caching can retain more root objects than the original two. Measure private
commit and working set as well as submission costs if many shaders are loaded.

## Integrate

From the renderer/d3d12 worktree, after Root Signature 1.1:

```bat
 git apply PATH\shaderwall-d3d12-specialized-root.patch
 python tools\specialized_root_integrate.py > build\specialized-root-integration.patch
 git apply --check build\specialized-root-integration.patch
 git apply build\specialized-root-integration.patch
 python tests\test_specialized_root_integrate.py
```

Use cmd.exe (not PowerShell's legacy text encoding) for the redirected patch.
The generator is intentionally fail-closed. Reconcile any changed root11 or
reflection anchors with the actual native fixes rather than reverting them.

Use the existing Zig D3D12/DXC experimental builds, adding the new validation
executables to their usual outputs:

- `d3d12_specialized_root_policy_test.exe`
- `d3d12_specialized_root_test.exe`
- `d3d12_specialized_root_dxc_test.exe`

Run each native test on WARP and with `--hardware`, using `--gpu-validation`.
For each test run all four ROOT11=0/1 and REPLAY=0/1 combinations. The native
test sets SPECIALIZED_ROOT internally for its two adapter owners. A requested
but unavailable Root 1.1 is an explicit skip (77), not a parity pass. Confirm
all debug warnings, errors and corruption remain absent, including teardown.

Native test covers full image parity for animated parameters, cursor, exposure,
reload, raw resource-free, b0-only and b1-only shaders, HDR LUT, and transition
to graph rendering. It asserts that actual compact masks are used, root cache
reuse, and failed source load retains the old PSO and root. The exact raw
resource masks are mandatory. If a compiler retains a bound but unused buffer
for a wrapped fixture, report the reflection and preserve the binding rather
than forcing an expected mask. The native test is supplied but not executed in
the authoring environment. Also validate actual desktop resize, format changes,
shader rollback, multiple monitors, and replay counters after switching between
shader layouts. Re-run the existing graph, LUT, editor, saver and replay tests.

## Experiment

```bat
set SHADERWALL_D3D12_SPECIALIZED_ROOT=0
rem reference
set SHADERWALL_D3D12_SPECIALIZED_ROOT=1
rem experiment
```

Keep other switches fixed; separately measure recording and replay modes, both
root versions and both compilers, counterbalance on an idle desktop. Use Aurora,
a minimal constant shader, a time/cursor/parameter shader and an HDR LUT shader.
Capture actual root masks printed at shader install, exact program identity,
submission stages, GPU draw time, total process CPU, working set, private commit,
VRAM and board power. Keep diagnostic output out of steady-state performance
measurements. Reuse the existing benchmark gates; do not compare across changed
shader code or transport. If replay hits show no benefit, that is a meaningful
result, not a reason to force specialization into production. No production
default change or merge. Root specialization for graph passes is deferred.

## Author-side evidence

800 portable assertions across 64 masks/LUT combinations passed with strict
C++17 clang++ and ASan/UBSan. Three Python focused integration/round-trip tests
passed, including fail-closed behavior and the previously supplied Root 1.1
converter. Live anchor checks were made against b56b2b6; a complete checkout and
Windows-native build were not available. No native correctness or performance
results are claimed.

## Measurement record (indicative only)

Replay enabled, per-hit submission: baseline 80.6 us, specialized root 83.1 us,
both stages 85.2 us. Replay removes recording, so a compact root has nothing to
save there.

Recording path, replay disabled: specialized 171 us against a baseline of
187 us, with the baseline itself varying from 171 to 202 us between rounds. The
difference is smaller than the measurement spread, so it establishes nothing.

The compact layout is functionally correct and costs nothing measurable, but its
benefit is unproven and must not be claimed until the idle-GPU wallpaper
measurement resolves it.

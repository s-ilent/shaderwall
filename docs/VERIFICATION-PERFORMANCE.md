# Verification performance overhaul — consolidated design

The first section records the initial slice for context. The **Second slice**
section below describes the current consolidated implementation.

Baseline inspected: `7577b1e36792bd10f1affda13f1a19bc4bb04690`.
This is a proposed integration, not Windows-qualified code. The authoring
host was Linux without Zig, MSVC, FXC, DXC or D3D. Native timings, performance
claims and the affected-component cache work are still open.

## Changes in this slice

- `verify --full`: existing quick checks and all inherited functional tests,
  corpus checks, version check, plus the existing DXC policy/runtime tests and
  a D3D12 offscreen draw using their emitted signed DXIL. No release packaging.
- `verify --release`: the same functional suite followed by the existing
  packaging, extracted-product tests and a DXC distribution/backend check.
  `validate_release.cmd` continues to invoke the release scope by default.
- `--cold`: bypass the tidy result cache and delete the isolated Zig caches.
  This is not yet a comprehensive cold shader-cache control.
- Each configured Zig program/test has a named build step; `assets` stages
  shared runtime resources, notices, shaders, fixtures and pinned DLLs.
  `build.cmd --build-only settings_test` builds only that executable;
  `build.cmd --build-only ShaderWall assets` builds the engine plus assets;
  `build.cmd --build-only dxc_runtime_test d3d12_probe assets` builds those
  two tests plus their runtime dependencies. Partial builds never install.
- Each worktree has a path-keyed default gate workspace. Explicit overrides
  are protected by an OS process lock. Source copying does not enumerate
  `.git`, build and distribution trees. The gate copies `.inl` dependencies
  and the validated pinned DXC dependency. Temporary and LOCALAPPDATA paths
  are per invocation. Success and failure reports survive.
- Staging and archive verification require all four DXC distribution files
  together if present, validating their hashes against the pin manifest.
  Historical archives with no DXC remain verifiable; release qualification
  explicitly requires DXC. A manifest is not independent provenance evidence.
- `verify.json` reports durations of static stages and every subprocess
  launched by the verification driver (including each MSVC/tidy TU). The
  gate's `gate.json` reports source snapshot, build, validator groups, corpus,
  DXC stages, packaging stages and total wall-clock duration. This does not
  yet instrument every GPU phase or child command inside a batch validator.

Existing regression assertions and the original validator scripts are not
removed or relaxed. The normal quick path is still the original static suite;
it is **not** yet the requested dependency-aware functional selection.

## Native profiling protocol

Run in dedicated worktrees, with no other builds or GPU workloads. Preserve
reference adapter/driver, Windows build, SDK, compiler, Zig, Python version,
worker limit, build options and power policy. Run the original baseline and
candidate on the same machine. Do not run original gates concurrently because
their workspace default was globally shared.

`profile_verify.py` is an external wall-time recorder. It runs the supplied
command unchanged and retains logs and actual exit codes; it never deletes
caches or edits source. Invoke it by absolute path from the baseline checkout
before applying this change; use a new output directory for every scenario.
Example commands (CMD):

```bat
python C:\path\profile_verify.py --out C:\reports\before-quick --label before-quick --repeat 3 -- verify.cmd --quick
python C:\path\profile_verify.py --out C:\reports\before-full --label before-full --repeat 3 -- verify.cmd --full
python tools\profile_verify.py --out C:\reports\after-quick --label after-quick --repeat 3 -- verify.cmd --quick
python tools\profile_verify.py --out C:\reports\after-full --label after-full --repeat 3 -- verify.cmd --full
python tools\profile_verify.py --out C:\reports\after-release --label after-release --repeat 3 -- verify.cmd --release
python tools\profile_verify.py --out C:\reports\after-cold --label after-cold --repeat 1 -- verify.cmd --full --cold
python tools\profile_verify.py --out C:\reports\after-unit --label after-unit --repeat 3 -- build.cmd --build-only settings_test
```

Before profiling baseline cold builds use a fresh isolated workspace and empty
Zig caches; explicitly set `SHADERWALL_GATE_WORKSPACE` to a distinct directory.
For direct builds, use a disposable worktree with `--build-only`; never clean
another agent's checkout. Provision the pinned dependencies once before
measuring, not inside timed commands. When profiling targeted builds, time the
native test separately too. The first run and subsequent runs are not assumed
cold/warm merely because of their index: record which caches existed.

For changed scenarios, apply one real, reversible edit in a disposable worktree
and record the diff and exact commands. Measure one unchanged rerun as well.
Restore the edit before the next scenario. Do not replace shader content with
comments only if evaluating functional invalidation.

| Scenario | Required evidence | Target (warm) |
|---|---|---:|
| Unchanged quick | TU compiler invocations, actual test selection | 15–30 s |
| Unchanged full | build actions, all native functional tests | 60–120 s |
| Leaf source/header | affected TU/product/test list | 15–30 s |
| Shader-only | no unnecessary C++ compilation/analysis, both backend draws | <15 s |
| Shared renderer | all consumers invalidated and exercised | measure |
| Focused unit | named target + actual test | <5 s |
| Release | package and extracted execution, independently timed | measure |

Baseline evidence available from AGENTS.md was approximately 100 seconds for
cold quick on a 24-logical-CPU machine; user-reported full was 10+ minutes.
Neither is a measured controlled baseline from this slice. No before/after
Windows results have been invented.

## Remaining integration work (do not mark complete)

1. Build and run on Windows. Confirm native compile, DXC runtime and DXIL
   offscreen test compatibility with the current production renderer. Run
   original full functional coverage and extracted distribution checks.
2. Accurate compiler-emitted translation-unit dependencies with safe positive
   result caches for both MSVC and tidy; include executable/toolchain identity,
   environment, flags, config and transitive includes. Guard against include
   search shadowing and additions/removals/renames. Do not use a regex-only
   include graph as evidence that a cache entry is valid. Explicitly test
   malformed source and dependency changes after cached successes.
3. Dependency-aware quick with a conservative unknown-input fallback, and
   `--shader NAME` using real D3D11 and D3D12 functional draws. No synthetic
   success on missing backend. Use named targets instead of full builds.
4. Separate dependency-aware CPU and GPU test orchestration. Deduplicate
   Python tests only when invocation semantics match; fixture generation and
   tests that take native binaries are not interchangeable with discovery.
   Bound workers and keep hardware performance tests serial.
5. Profile per-process build actions, FXC/DXC compile, GPU initialization,
   draws, queue/fence synchronization and readback. Consolidate the native
   harness around shared devices and targets without removing lifecycle cases.
6. Verify shader caches against wrapper/metadata/options/toolchain and dependent
   source identity before removing explicit `--no-cache` validation calls.
   Preserve intentional cold/warm and corrupt-cache regressions.
7. Run the acceptance matrix, including concurrent Windows worktrees; update
   AGENTS.md to require affected-component checks per development commit only
   after the new selector is verified. Keep real hardware benchmarks and
   physical display validation distinct from functional assertions.

## Second slice — current status (supersedes first-slice limitations above)

The combined installer now composes the first slice with `phase2.py`.
The following changes are proposed against the same baseline:

### Static result cache

MSVC uses `/showIncludes` with `VSLANG=1033`; clang-tidy requests Clang's
include trace (including skipped includes). For tidy, use a matching
clang-cl installation/version to enumerate implicit include search paths.
Cache only successful analyses. The context covers executable and adjacent
DLL/config identity, flags, environment, OS, configuration, the previous
compiler-emitted include closure, and actual dependency bytes. Hash each
shared header once per pass. Hash names in the include-search namespace
separately from content: a new, removed or renamed name can change include
resolution even without modifying a previously included header. Changes to
unrelated existing shader bytes do not change the static dependency key.
Unknown/missing traces, ambiguous roots, links, computed optional include
probes, escaping includes and time-dependent macros disable reuse rather
than being guessed. `--all` and `--cold` bypass both static caches. The
worktree-specific driver lock protects the compile database and cache files.

This is conservative, not an assertion that every native toolchain's trace
is complete. In particular validate real cl.exe /Zs + /showIncludes output,
clang-tidy's forwarded clang-cl trace flags, actual MSVC/SDK/LLVM search
roots, and normal Windows cacheability. If tracing is unavailable, the
analysis runs normally. Do not change that fallback to an assumed hit.
The portable test exercises actual clang-cl syntax and transitive failure;
it does not execute clang-tidy or Microsoft's compiler. Whole-project
formatting and the baseline static-analysis configuration set remain intact.

### Scope selection

`verify --quick` uses the last successful functional source snapshot, not
HEAD or file timestamps. It hashes tracked and untracked source inputs,
tool context and provision manifests. First run/unknown context or changed
production C++/headers/unknown paths selects full; source additions,
removals or renames also select full (with additional native shader probes
for resolvable changed payloads). Existing leaf test sources select the
validator groups that execute their binaries; existing native shader
edits select the targeted probe and conservative related validator groups
including Python discovery. An unchanged quick run builds/runs a small
CPU smoke. The source baseline advances only on successful stable input;
no runtime pass is replayed. `--full` and `--release` preserve the original
functional assertions and run the new dual-backend reference fixture.
Known changed native shaders are also exercised when identifiable from the
baseline. `--shader NAME` runs git hygiene and only the two named native
probe targets plus their assets; no syntax/tidy or whole product build.

The selector is not yet a complete Zig compile-dependency graph. In
particular production leaf C++/header changes still select full; it is
intentional conservative behavior until the actual build configurations
can be indexed. The first quick run therefore may still be slow. Existing
shader changes may select the expensive editor export group. A checkout
regression compares validator executable references against the explicit
named-target table. Keep that mapping updated as validators evolve.

### Native shader harness

`tests/shader_verify_test.cpp` is one source built as separate FXC/D3D11
and DXC/D3D12 targets. This preserves the existing compile-time graph
compiler choice and uses production `Renderer`/`SingleRenderer`, including
native metadata and HDR LUTs, graph history and actual readback. Each
backend uses one WARP device and renderer, with a 64x36 SDR output. It
first checks every pixel of a known red fixture, then runs two frames per
requested native shader. It verifies shader container type and native
opaque alpha; arbitrary graph output is not given an invented brightness
threshold. FXC stages two copies before mapping, reusing staging resources;
DXC uses the production one-outstanding-readback rule and measures fence
wait separately. It logs device/resources, graph compilation, native
compile/install, submission, synchronization and readback timing. No
visible window or hardware performance benchmark. `.hlsl` and `.swg`
are supported, GLSL/JSON and raw packages remain on their existing
validators. Unsupported input explicitly fails. This is a smoke test of
actual execution, not a cross-backend image-equivalence oracle or physical
HDR verification. The C++ probe has been inspected against the repository
interfaces but must be compiled, formatted and executed on Windows.

### Python deduplication

Full/discovery-owned groups run unittest discovery once. The five batch
validators skip eight exact standalone unittest calls only when invoked
with the internal `--discovery-owned` flag by the gate. Direct validators
run them as before. Native-argument invocations (metadata probe), shader
output subprocess wrappers and fixture generation remain separate. Validate
that discovery runs the same cases with the same environment; do not skip
an assertion merely to improve timing. Native CPU test pooling remains open.

### Actual portable evidence

`tools/profile_dependency_cache.py` generated 16 real clang-cl TUs sharing
3,500 inline functions, with a four-worker pool. One observed run:

| Scenario | Seconds | Compiler invocations |
|---|---:|---:|
| Baseline every unit | 0.3592 | 16 |
| Cold cache | 0.4670 | 16 |
| Warm unchanged | 0.1436 | 0 |
| Shader-only edit | 0.1526 | 0 |
| Leaf header edit | 0.1880 | 1 |
| Shared header edit | 0.5128 | 16 |
| Intentional failure | 0.1833 | 1 (failed) |
| Repeat failure | 0.1778 | 1 (failed) |

This is a small Linux synthetic experiment with clang-cl 17, not the
actual ShaderWall Windows validation workload. Cold/shared invalidation
adds cache overhead; warm scenarios remove compiler work. Retain reports
for representative Windows runs before declaring the 5/15/30/120-second
performance targets met. Standalone portable tests: 31 passed, one
checkout-dependent mapping test explicitly skipped. See bundle transcript.

### Codex acceptance checklist (still open)

1. Apply the consolidated bundle to current main (or reconcile if another
   track changed anchors). Format new C++ code. Run the actual Python suite
   and native validator-target mapping test. Confirm both compilers and the
   exact clang-tidy trace command function in the installed tools.
2. Run gradient, culture, HDR Aurora and newly imported Aurora through both
   actual WARP probes. Test missing DXC, deliberately invalid HLSL, invalid
   graph and missing shader. Confirm no fallback/false pass. Inspect RGB
   output; if a graph requires a specific pixel invariant, add one rather
   than inventing universal tolerance. Keep existing literal tests intact.
3. Profile baseline/candidate on Windows. Confirm shader-only changes launch
   zero unnecessary C++ compilations/analyses on warm cache; repeat after
   leaf source/header/shared-header edits, added/removed/renamed dependencies
   and tool/config changes. Confirm concurrent worktrees, clean, cold builds,
   full coverage and release archive extracted backend check.
4. Finish safe persistent shader compile caches (FXC actual DLL identity,
   DXC identity, wrapped source/options/metadata, dependent bytes), including
   cache isolation from temporary config and explicit cold invalidation.
   Do not remove `--no-cache` assertions until their intent is established.
5. Index actual Zig target dependency/configuration sets for production leaf
   changes, share compiled third-party components when flags match, reduce
   unnecessary asset/source snapshot copying, and schedule independent CPU
   tests with bounded concurrency. Do not parallelize GPU timing workloads.
6. Extend the shared native harness to reuse compiled shader objects across
   parameter cases and batch D3D12 submissions/readbacks where resource
   lifetimes permit. Preserve the distinct init/recovery/swapchain tests.
   Instrument compiler-only versus installation and actual GPU execution
   granularly. The existing signed-DXIL runtime test remains in the full gate.
7. Only integrate after native functional and release qualification. Report
   actual before/after wall-clock times and any remaining bottlenecks. No
   Windows/GPU timing or complete acceptance is claimed by this bundle.

## Slice 3 — persistent bytecode records and CPU scheduling (d11b497)

Main advanced seven commits from the initial base, including Aurora's native
parity sweep (212 combinations, reported two minutes after compile-once),
new animation policy/ABI tests, and a worktree-keyed release workspace helper.
This handoff preserves all four added animation/static tests and the extended
Aurora sweep. The cumulative installer supersedes the helper with the locked
workspace implementation. The 14 CPU transfer anchors were checked against
current main through GitHub; the current catalogue has 45 native entries.

### Cache identity and lifetime

`tests/verify_shader_cache.h` stores a length-prefixed full key, SHA-256 of
bytecode, and bytecode in one record, selected by SHA-256 of the key. Exact
key comparison also protects against misplaced records. Records have bounded
sizes, unique publication directories, atomic rename, no delete-before-replace,
and no publication after failure. Windows SHA uses the existing advapi32
CryptoAPI; the portable test uses OpenSSL only on the host side. This is a
trusted worktree-local disposable cache, not authentication against malicious
writers. A compiler identity includes the actual loaded native DLL hashes and
probe executable hash; the latter conservatively captures options and wrapper
implementation changes. The exact generated source and explicit backend,
profile, entry and policy distinguish native and graph bytecode. Schema and
other runtime values are parsed and packed freshly even on a hit. A graph
pass's wrapper carries the compile-relevant schema; other package metadata is
reconstructed before installation. DXIL validation and container classification
run on hits and real PSO/pixel installation and rendering are always required.

The cache is not used by production renderer processes; it is enabled only
by the isolated gate and bypassed by `--cold`. All existing exact regressions
and runtime cache miss/corruption tests remain. The harness uses a red native
reference and a distinct green graph buffer-to-image reference, then the actual
shader with two frames. Arbitrary graph pixels may legitimately be black;
smoke output is not a golden-image or authored-color comparison. D3D11 batches
copies. D3D12 is still one outstanding readback per offscreen renderer.

The existing Python import compiler gets adjacent DLL fingerprints, stable
context identity, and a SHA sidecar containing both cache key and payload hash.
Missing, corrupt, renamed or torn pairs are misses. The verification gate uses
a run-local isolated LOCALAPPDATA cache, so repeated GLSL/JSON translations
inside that invocation can reuse bytecode; cold/direct validators retain the
uncached cases. Do not enable cross-run external tool reuse in the gate until
actual DLL resolution (including PATH/system/dynamic loads) is proved. The
existing production import/graph caches are not replaced by this slice.

### Scheduling

One build precedes an allowlisted CPU phase. The native CPU commands match the
standalone validator commands exactly; the gate owns those invocations and the
batch scripts skip them only when explicitly called with `--cpu-owned`.
Direct validators retain all checks. Eight audited Python modules can share the
bounded worker pool; unknown modules are not silently excluded. Serial modules
run after the existing fixture-producing validators, with a fallback to original
unittest discovery if nested packages appear. No GPU/elapsed-time/desktop
work is run in this pool. Workloads use private scratch and configuration dirs.
Report rows retain each command and its log, plus actual batch wall time. If
any task fails, all completed sibling diagnostics are retained and the gate
fails. `SHADERWALL_JOBS` defaults to four for this pool, capped at eight.

### Measurements and coverage

Portable `profile_verify_schedule.py` uses actual clang-cl `/Zs` subprocesses,
16 translation units with a common 7,000-function header, no result cache,
three alternating repetitions: serial median 1.845735 s, four-worker median
0.665434 s, 2.7737x speedup (63.95% lower wall time). All 96 compiler invocations
succeeded. These are scheduler mechanics on Linux, not a measurement of the
ShaderWall validators or the target PC. Full JSON and per-job rows are included.
Portable C++ cache tests use real SHA-256 and concurrent writers; six import
cache tests exercise the transformed retrieved function excerpt with mock
shader compiler subprocesses. No native FXC/DXC timings or GPU runs here.

Full/release now explicitly run the new smoke against the complete bundled
native catalogue, rather than only a known fixture or changed entries. This is
an expansion of coverage, not evidence that the 60–120 s target is met. Measure
cold/warm FXC/DXC compilation, LUT setup, WARP execution and readback separately;
if the expanded regression is slow, improve shared resource and bytecode reuse
rather than dropping cases. Keep the extended Aurora sweep before release or
kernel changes and separate hardware-only measurements.

### Native handoff / open gates

1. Apply the cumulative transformations only on a clean reconciled checkout;
   check all anchors and Python syntax, review diff, format new C++ files.
2. Run native existing and new tests. Confirm the actual MSVC and clang-tidy
   traces are complete and that both real GPU backends execute. Check C++
   compile configuration and native SHA/rename behavior on Windows. The Linux
   portable record test is not proof of the Windows CryptoAPI path.
3. Run cold/warm targeted shader tests, observe cache counters, edit a leaf
   pass, intentionally break source twice, corrupt cache, vary compiler pin
   and options. Confirm real GPU draw/readback on hits. Retain all logs.
4. Measure the whole original before/after matrix using the actual same
   machine, report different coverage separately. Test concurrent worktrees.
5. Audit Zig's existing C-object cache before introducing static libraries for
   ImGui/dp_intl. Factor only truly identical options; keep test `-UNDEBUG`,
   developer UI and product configurations distinct. Do not assume library
   factoring saves compilation until measurements confirm.
6. Complete exact per-TU dependency-driven production functional selection,
   graph/source cache identity for the old runtime paths, and migrate exact
   legacy GPU regressions to the common harness with no lost assertions. Do
   not enable persistent external tool reuse based solely on adjacent DLLs.
   General D3D12 batched readbacks require explicit slot lifetime redesign;
   preserve teardown/recovery tests and don't bypass production fence rules.

## Slice 4 — Zig build reuse and production dependency evidence

The current base already owns the DXC test cohort. The cumulative installer now
preserves those original targets/flags, stages their original DLL install steps
via `assets`, and adds the new probe targets without duplicates. The earlier
installer was not safe to apply unmodified to this base.

Default source staging uses the clean-copy path, with content-keyed staging
mtime records so an edited input cannot inherit the same cached mtime simply
because its source timestamp was restored. All generated outputs are still
removed. A content-checked incremental source mirror is an opt-in experiment
(`SHADERWALL_INCREMENTAL_MIRROR=1`) rather than a default optimization: the
portable 61.76 MB / 1,001-file staging benchmark produced 0.147 s copy-all vs
0.245 s mirror medians. Warm mirror writes zero source bytes, but additional
hashing/metadata work costs time on this host. The relevant native experiment
is combined snapshot + Zig build time, with stable compiler file identities.

The opt-in `SHADERWALL_SHARED_TEST_LIBS=1` experiment factors identical test-only
ImGui/gettext cohorts into shared archives. It does not combine production and
test configurations. No latency win or linker parity is asserted; Zig may
already reuse all constituent object files. Use `SHADERWALL_ZIG_PROFILE=1` for
verbose compiler commands and step summaries, and compare cold and warm builds
with both archive settings in separate workspaces. Keep the default unchanged
until the complete Windows test matrix passes and measurements justify adoption.

A separate shadow impact report (`SHADERWALL_BUILD_IMPACT=1`) hashes real linked
outputs of full builds and proposes groups using the existing target mapping.
No report updates its baseline on a failed gate, and no runtime test is skipped
based on these observations. `verify_depgraph.py` indexes actual compiler
emitted dependencies using a complete separately enumerated configuration/TU
roster. The portable test validates distinct conditional dependencies for the
same source under two compile configurations. Neither output equality nor
compile depfiles alone cover direct source-reading Python tests, runtime
fixtures, generated resources, or unobserved configurations. Native qualification
must cross-check the proposed groups against actual dependency traces and the
full gate before production leaf selection is narrowed. See v4 README for the
exact integration and profiling protocol.

## Slice 5 — offscreen GPU verification reuse

The bounded same-queue readback scheduler does not change the production D3D12
single outstanding result contract. Each independent shader lane owns a real
production offscreen renderer and its graph state; the shared adapter/queue
submits one frame per lane, waits on the last monotonically increasing fence,
consumes every readback, and only then advances the frame or changes the shader.
The default remains serial. For 45 × 2 catalogue draws width four changes
explicit frame-wave waits from 90 to 24, not necessarily actual blocked waits.
Portable mock tests prove ordering, identity, feedback isolation, tails and
failure propagation; the real known-colour fixture and complete per-frame digest
A/B runner still require Windows. The profiler compares identical inputs and
serial/batched frame SHA-256, and retains successful and failed timings/logs.
Do not treat a CPU-side scheduling count as GPU performance evidence.

The existing D3D11 shader output regression uses three reusable presentation
surface/staging sets and exact wrapped-source PS reuse, preserving all 15 draw
sites, numeric comparisons, scene/presentation boundaries and LUT switching.
Its explicit determinism repeat recompiles. It measures compile/surface/submit/
map/read time and validates every rendered output; no pixels are cached.

The optional shared WARP ABI suite builds five existing test bodies in separate
TUs and shares only the device and immediate context. Test-local graphs,
resources and assertions remain separate; context is cleared before/after each
case and device removal checked. The standalone tests and timing-sensitive
hardware path remain authoritative until A/B native qualification. Do not
count an extra build cohort as an optimization without measuring compile cost.

The DXC cohort had 17 additional built-but-uninvoked tests: eleven CPU policy
and six exact offscreen tests are now included explicitly. Foundation remains
extended because it has explicit skip modes. This is expanded regression
coverage, not a latency saving. Full/release profiling must include it.
See v5 README for executable commands, qualifications and limitations.

## Execution coverage governance (v6)

Use the explicit native roster in `tools/verify_coverage.py`; adding a new test
source or built validation executable without assigning a scope is a gate error.
Full gates reconcile installed validation artifacts with the roster. Individual
case invocations are tracked independently from build prerequisites and successful
parent scripts. Standalone batch scripts emit markers only after the original
commands succeed; CPU-transferred tests are evidenced by their own subprocess
rows. A marker detached from the command fails the source audit. Required native
execution evidence is not a claim that skipped preconditions were satisfied.

`test_gt7.py` is run as a standalone numeric regression with a positive-case
PASS marker, not as unittest discovery. The HDR output wrapper must receive its
native executable and shader-directory arguments from its owning validator.
Positive unittest counts and skip counts are recorded in coverage reports.
This corrects the v2–v5 deduplication proposal.

Review the retained `coverage.json` alongside `gate.json`; use
`tools/verify_timing.py` for non-overlapping phase totals and report-context
comparisons. Do not set performance budgets before collecting native baselines.
The full and release scopes are intentionally broader than the original gate;
comparisons with older runs that did not exercise the same tests are not
like-for-like. The original authoring sweep, hardware-only qualification, and
measurement scopes remain explicitly outside ordinary full-gate pass claims.

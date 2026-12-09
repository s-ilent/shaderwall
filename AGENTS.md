# ShaderWall agent instructions

## Verification

Run `verify --quick` before development commits. It checks git hygiene,
formatting, UI boundaries, string lifetimes and incremental MSVC/clang-tidy
analysis, then runs the affected functional groups. Unknown dependencies and
production C++/header changes currently select the complete functional suite.
A missing successful source baseline also selects full verification. No runtime
result is cached: even an unchanged quick run executes a small CPU smoke test.
`verify --shader NAME` exercises a native HLSL/SWG shader in the production
D3D11/FXC and D3D12/DXC offscreen renderers; it does not substitute for all
applicable regressions or physical display checks.

Run `verify --full` at integration milestones. `verify --release` adds the
packaging and extracted-distribution checks and is required before publishing.
`--cold` bypasses both static caches and clears isolated Zig caches. Use `--all`
to bypass static caches alone. Clean translation-unit results are reusable only
when compiler identity, flags, environment, include namespace and transitive
file content match. An incomplete include trace means rerun, not pass. Do not
modify the same source tree while verification is running.

The isolated gate defaults to clean source copies. Set
`SHADERWALL_INCREMENTAL_MIRROR=1` to pilot the content-checked source mirror;
all generated artifacts are still removed before each build. Snapshot reports
record copy/reuse counts. A cold run ignores this experiment. The default
clean-copy staging timestamps are retained only for unchanged input digests;
restored source mtimes cannot hide same-size edits.
Set `SHADERWALL_BUILD_IMPACT=1` to report native output changes against the
last successful profiled full build. This shadow report does not omit tests. Use
`SHADERWALL_ZIG_PROFILE=1` to retain Zig command/step diagnostics and
`SHADERWALL_SHARED_TEST_LIBS=1` for the opt-in shared test archive experiment.
Keep the default build until Windows parity and performance are established.

Each checkout has a separate default verification workspace and process locks.
Successful and failed runs retain timing reports and logs. Named Zig targets
are available via `build.cmd --build-only NAME [NAME ...]`. Do not install or
clean another agent's build, or remove regression assertions to improve timing.
The functional and release gates require verified pinned DXC and ImGui.
D3D12 policy and exact offscreen tests are explicitly executed (not merely
built); foundation's hardware/composition/debug checks remain extended.
GPU tests run serially outside the CPU pool. The catalogue probe can opt into
`SHADERWALL_D3D12_VERIFY_BATCH=2` (or 3/4) for same-queue independent shader
lanes, preserving each renderer's single outstanding readback. Default is 1
until Windows WARP/hardware qualification. No runtime pixels are cached.
`SHADERWALL_SHARED_ABI_SESSION=1` exposes an experimental named WARP suite;
`validate_abi_session.cmd --serial` and `--shared` compare the same five
original test bodies on their existing fixture inputs. Keep original gate
calls and hardware timing separate until native qualification.
Full/release also smoke-render the bundled native catalogue on both backends.
The offscreen probe cache stores only compiled bytecode: it verifies compiler
and executable identities, the exact wrapped source/options and SHA-256 of
cached bytes. A hit always executes real renderer installation/draw/readback.
`--cold` bypasses this cache. Legacy import compilation may reuse bytecode
inside one verification invocation, but its cross-run cache is not enabled
until all external compiler DLL dependencies have been verified. Direct
validator commands retain their explicit cold cases.
Audited CPU-only tests run in a bounded pool (`SHADERWALL_JOBS`, default 4,
cap 8); all GPU, timing and unknown Python workloads remain serial. Preserve
standalone validator coverage. Retain `validate_aurora.cmd` as the extended
numeric sweep before release or after touching Aurora's kernel, with source
parity explicitly skipped if the original authoring page is unavailable.

`verify --audit` runs the complementary analysers. Cppcheck is not installed on
this machine, so that stage reports UNAVAILABLE rather than passing.

The `string-lifetime` stage bans a pointer taken from a `swutf8` temporary, that
is `swutf8::bytes/path/generic/widen(...).c_str()` on one line. Those helpers
return an owned `std::string`, so the pointer dies at the end of the full
expression. A member field or a deferred callback that keeps it is a
use-after-free no compiler reports. Use a named local, because the stage is
mechanical and does not depend on reviewer attention.

Never present a stage as passed when it reported SKIP or UNAVAILABLE. Report
which checks ran and which did not.

### Verification engineering rules

- Verification latency is a first-class engineering metric. Retain successful
  and failed timing reports. Measure before/after with the same source, scope,
  toolchain, cache temperature and coverage. Do not claim a win from a removed
  test, a skipped precondition or an unmeasured operation count.
- Register every native test source, binary and execution case in
  `tools/verify_coverage.py` (or its explicit CPU/direct group roster). Full
  gates compare the actual built validation inventory and require current-run
  invocation evidence for each required case. Keep standalone validators usable.
  Tests in Python unittest discovery must be discoverable; other scripts must
  have an explicit invocation and purpose. Build success is not test execution.
- Extended tests, diagnostics, measurements and integration support binaries
  must have an explicit reason and invocation/owner. Do not count them as
  ordinary passing tests. Report skips separately from passing assertions.
- Prefer independent CPU work in bounded pools, GPU resource reuse and deferred
  synchronization where equivalent. Keep dependency-keyed caches limited to
  reproducible compilation/analysis artifacts; never cache runtime pass results.
  Unknown dependencies expand scope, not shrink it.
- Audit coverage and latency at integration milestones. Compare native serial
  and experimental paths before enabling optimisations. Revisit the largest
  measured stages first rather than adding speculative complexity.

`coverage.json` records execution evidence, omissions and explicit exclusions;
`execution-accounted-for` means required child invocations returned zero, not
that all optional assertions ran. A missing test, missing executable, missing
marker or wrong invocation is a gate failure. Review the actual logs for skips.

## Build

`build.cmd` runs `zig build` for `x86_64-windows-gnu` and puts products in
`build\bin`, test executables in `build\validation`, and shaders and fixtures
beside the products. Zig 0.17.1 must be on `PATH`. The MSVC toolchain is only
used by the verification stages; validators run the prebuilt test executables.
`clean.cmd` removes generated build, cache and staging trees.

A plain `build.cmd` then stages the products into
`%LOCALAPPDATA%\ShaderWall\app` so a developer can run them without copying.
Automated validation must never replace an installed application, so every
`validate_*.cmd` calls `build.cmd --build-only`, which stops after `build\bin`.
`SHADERWALL_NO_INSTALL=1` does the same for a direct `build.cmd` call, and the
release gate sets it as well.

## Commits

Keep formatting changes in their own commit, with no functional edit in it.
Keep a follow-up fix in its own commit. Do not reformat files you are not
otherwise touching.

Do not commit build output. `.gitignore` covers it, and `verify --quick` fails
on tracked artifacts.

## Correctness claims

Static analysis proves neither runtime nor visual correctness. Do not claim that
a change works because it compiles, because tidy is quiet, or because the gate
passed. State what was actually run and what was not.

The release gate is offscreen only. Anything visual needs a human or a rendered
export.

## Existing behaviour

Preserve the regression tests and performance gates. Do not weaken a test to
make a change pass. If a test is wrong, fix it deliberately and say so.

Do not add runtime dependencies to the renderer. The settings editor may use
its own, but the resident engine must not.

## House style

`.clang-format` reflects the existing compact style with no column limit. Do not
reflow dense lines by hand or sort includes; `SortIncludes` is off by design.

Comments explain constraints, lifetimes and Win32 quirks. They do not narrate
the code or record review history.

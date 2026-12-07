# ShaderWall agent instructions

## Verification

Run `verify --quick` before every commit. It covers git hygiene, formatting,
syntax from the real MSVC environment, and clang-tidy over `src`. On this machine
(24 logical CPUs) it takes about 100 seconds cold; a repeat run with no source
change is faster because clean tidy units are cached in `build/verify-cache.json`.
`--all` ignores that cache. The per-unit stages run in parallel up to 16 workers;
set `SHADERWALL_JOBS` to bound them further on a loaded desktop.

`verify --full` before declaring substantive work complete. That adds the build,
the nine validators and the release gate. The gate copies its sources into a
persistent workspace at `%TEMP%\shaderwall-gate-workspace` and keeps the Zig
caches there, so an unchanged rebuild is far cheaper than a cold one. It needs
`third_party/imgui` fetched. Use `--cold` (passed through to `release_gate.py`)
for a pre-publish run that must prove a from-scratch build.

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

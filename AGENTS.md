# ShaderWall agent instructions

## Verification

Run `verify --quick` before every commit. It covers git hygiene, formatting,
syntax from the real MSVC environment, and clang-tidy over `src`. It takes about
two minutes.

Run `verify --full` before declaring substantive work complete. That adds the
build, the nine validators and the release gate. It takes about fifteen minutes
on the build machine and needs `third_party/imgui` fetched.

`verify --audit` runs the complementary analysers. Cppcheck is not installed on
this machine, so that stage reports UNAVAILABLE rather than passing.

Never present a stage as passed when it reported SKIP or UNAVAILABLE. Report
which checks ran and which did not.

## Build

`build.cmd` runs `zig build` for `x86_64-windows-gnu` and installs products in
`build\bin`, test executables in `build\validation`, and shaders and fixtures
beside the products. Zig 0.17.1 must be on `PATH`. The MSVC toolchain is only
used by the verification stages; validators run the prebuilt test executables.
`clean.cmd` removes generated build, cache and staging trees.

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

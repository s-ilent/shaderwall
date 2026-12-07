# Code quality and static analysis

Reproducible verification for ShaderWall. Every tool runs offline against the
source tree; none becomes a runtime dependency.

## Entry point

```
verify --quick        git hygiene, formatting, syntax, UI boundary, clang-tidy on src
verify --full         quick plus build, validators and the release gate
verify --audit        cppcheck, MSVC /analyze, ASan capability probe
verify --fix-format   apply clang-format in place, whitespace only
```

`verify.cmd` enters the real MSVC environment through `SHADERWALL_VCVARS` and puts
LLVM on `PATH`. `tools/verify.py` holds the logic. `--json PATH` writes machine
readable results, `--all` ignores the clang-tidy result cache.

C++23 is selected for the Zig build and clang-cl analysis. MSVC defaults to
`/std:c++23preview`; set `SHADERWALL_MSVC_STD=/std:c++23` with a compiler
that supports the final mode. For a newer Visual Studio installation, point
`SHADERWALL_VCVARS` at its `vcvars64.bat` before running verification.

Every stage reports PASS, FAIL, SKIP or UNAVAILABLE. A missing tool is
UNAVAILABLE and never counts as a pass. Any FAIL exits non-zero.

## Cost

Measured on the 24-logical-CPU build machine before and after the stage
parallelisation:

| Stage | Before | After |
|---|---|---|
| `clang-format` over 119 files | 8.3 s (one process per file) | 1.2 s (batched) |
| `cl /Zs` over 45 units | ~40 s serial | ~10 s, up to 16 workers |
| clang-tidy over 4 units | 142 s serial | ~91 s, 4 workers |
| ui-boundary over 13 headers | not previously checked | ~0.1 s |
| `verify --quick` total | 194 s | ~100 s |

`settings_editor.cpp` is a 1938-line unit that costs ~70 s by itself, so the
clang-tidy stage is bounded by its slowest unit rather than by the worker count.
Raising workers further does not help that stage. A clean unit is recorded in
`build/verify-cache.json` keyed on its content, the whole project header set,
`.clang-tidy`, the compile flags and the clang-tidy version; a repeat run reuses
it. Only units that produced no error are cached, so a cached pass can never
mask a live failure.

## Tools

| Tool | Version | Role |
|---|---|---|
| Zig | 0.17.1 | Builds products and tests for `x86_64-windows-gnu` |
| MSVC | 19.44.35229 | `cl /Zs` syntax-checks every unit with the build defines |
| clang-format | 23.1.5 | LLVM on `PATH` |
| clang-tidy | 23.1.5 | driven by `build/compile_commands.json` |
| Cppcheck | absent | reported UNAVAILABLE, never assumed clean |
| MSVC `/analyze` | via cl | audit stage |
| glslang, SPIRV-Cross | Vulkan SDK 1.4.363.0 | shader checks stay in the gate; HLSL uses the shipped compiler |

`tools/verify.py` emits `build/compile_commands.json` through clang-cl using the
same defines and include paths as `build.zig`, so tidy analyses the source
configuration rather than an approximation. The product and test build uses Zig.

The MSVC syntax stage deliberately omits `build.zig`'s `-include zig-shim.h`.
That header only back-fills `D3D11_SHVER_*`, which the Zig/mingw-w64 toolchain
lacks and the Windows SDK already supplies, so MSVC checks the same sources
without it. The stage is cross-compiler coverage, not the shipping compiler.

## Configuration

`ColumnLimit: 0`, no include sorting, no reflowing. The formatting commit is
whitespace only.

`.clang-tidy` enables `clang-analyzer-*`, `bugprone-*`, `performance-*`,
`portability-*`, `misc-include-cleaner` and `misc-definitions-in-headers`. Four
`bugprone` checks are disabled because they fire continuously on idiomatic code:
`easily-swappable-parameters`, `narrowing-conversions`,
`implicit-widening-of-multiplication-result` and `reserved-identifier`.
Modernization, readability and Core Guidelines families are deliberately absent.

## Findings

Roughly 850 findings across four translation units, dominated by three classes.

The exact total depends on how the compiler resolves system headers: a bare
clang-tidy run reports 859, a run with a partial `INCLUDE` set reports far
fewer because some headers stop resolving. Counts are therefore recorded as
a baseline rather than a threshold. The gate fails on errors, not on this
number changing.

| Check | Count | Class |
|---|---|---|
| `misc-include-cleaner` | 576 | Accepted. Header-only design; declarations arrive transitively. |
| `bugprone-signed-bitwise` | 114 | Accepted. Win32 flag arithmetic. |
| `portability-avoid-pragma-once` | 97 | False positive for the Zig and MSVC Windows targets. |
| `bugprone-invalid-enum-default-initialization` | 16 | Accepted. D3D structs filled before use. |
| `bugprone-empty-catch` | 12 | Accepted. Malformed-metadata paths, documented per site. |
| `performance-no-int-to-ptr` | 11 | Inapplicable. LPARAM callback contract. |
| `performance-use-std-move` | 9 | Minor. |
| `performance-unnecessary-value-param` | 6 | Minor. |

### Fixed

`bugprone-use-after-move` in the cubemap loader. The first face moved inside the
loop that reassigns it. It moved exactly once, but the shape was fragile; the
move now happens before the loop.

`bugprone-invalid-enum-default-initialization` in the fullscreen probe.
`QUERY_USER_NOTIFICATION_STATE` has no zero value; it now starts at
`QUNS_ACCEPTS_NOTIFICATIONS`.

`bugprone-exception-escape` in three destructors: staging cleanup, the import job
and the test fixture cleaner. Each called a filesystem or future operation that
can throw during unwinding, which terminates the process. All three are noexcept
with a catch-all, which is the destructor contract rather than a suppression.

MSVC `/analyze` reported 65716 bytes of stack in the telemetry constructor, all
of it the 32 KiB environment buffer. That constructor can run on a worker thread,
so the buffer moved to the heap.

### Accepted

The empty catches convert parse failures in Steam manifests and the appinfo cache
into "not present". Two carry comments, which tidy still reports because the
statement body is empty.

The integer-to-pointer casts are `LPARAM` conversions in enumeration and
`WM_POWERBROADCAST` callbacks, which is the documented Win32 contract.

The switch without a default falls through to `DefWindowProcW`.

## Limitations

Cppcheck is absent, so that complementary analyser is UNAVAILABLE and coverage
rests on clang-tidy and the compiler.

ASan is not run against the Zig-built objects. The audit probe targets the MSVC
toolchain and reports SKIP rather than claiming coverage.

clang-tidy covers `src/` only. `tests/` is compiled by the syntax stage and
exercised by the gate.

Static analysis cannot establish visual or runtime correctness.

## Policy

Warnings are recorded and classified, never silenced with `NOLINT` to obtain a
green report. New errors fail the quick stage.



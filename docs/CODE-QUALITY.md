# Code quality and static analysis

Reproducible verification for ShaderWall. Nothing here adds a runtime dependency:
every tool runs offline against the source tree.

## Entry point

```
verify --quick        git hygiene, formatting, syntax, clang-tidy on src
verify --full         quick plus build, validators and the release gate
verify --audit        cppcheck, MSVC /analyze, ASan capability probe
verify --fix-format   apply clang-format in place, whitespace only
```

`verify.cmd` enters the real MSVC environment through `SHADERWALL_VCVARS` and puts
LLVM on `PATH`. `tools/verify.py` holds the logic and can be driven directly when
the environment is already set. `--json PATH` writes machine readable results. Full verification builds only in the isolated release-gate tree; settings and multi validators reuse that fresh build. Their standalone invocations still build first.

Every stage reports PASS, FAIL, SKIP or UNAVAILABLE. A missing tool is
UNAVAILABLE and never counts as a pass. The summary is INCOMPLETE when any stage is skipped or unavailable. Quick/full exit non-zero if required checks do not pass; audit treats unavailable optional tools as incomplete, not a failure. Any FAIL exits non-zero.

## Tools

| Tool | Version | Notes |
|---|---|---|
| MSVC | 19.44.35229 | `cl /Zs` gives syntax and semantics from the real build |
| clang-format | 23.1.5 | `C:\Tools\llvm-23.1.5` |
| clang-tidy | 23.1.5 | same tree, driven by `build/compile_commands.json` |
| Cppcheck | not installed | stage reports UNAVAILABLE |
| MSVC `/analyze` | via cl | audit stage |
| dxc, fxc, glslang | Vulkan SDK 1.4.363.0 | shader validation stays in the gate |

`tools/verify.py` generates `build/compile_commands.json` from the flags the build
uses for normal targets, through clang-cl, including UTF-8 mode and editor-specific defines. The generated database uses argument arrays to preserve paths containing spaces and is not tracked. The syntax pass is a common-flags check; the release gate still compiles each target with its actual build flags.

## Configuration decisions

`ColumnLimit: 0`, no include sorting, no reflowing: the formatting commit is
whitespace only across 89 files.

The `.clang-tidy` profile enables `clang-analyzer-*`, `bugprone-*`,
`performance-*`, `portability-*`, `misc-include-cleaner` and
`misc-definitions-in-headers`. Four bugprone checks are disabled where they fire
continuously on idiomatic code: `easily-swappable-parameters`,
`narrowing-conversions`, `implicit-widening-of-multiplication-result` and
`reserved-identifier`. Modernization, readability and Core Guidelines families
are deliberately absent.

## Findings

clang-tidy over four translation units: 842 warnings before remediation, 839
after.

| Check | Count | Assessment |
|---|---|---|
| `misc-include-cleaner` | 160 | Header-only design, declarations arrive transitively. Not defects. |
| `bugprone-signed-bitwise` | 52 | Win32 flag arithmetic. Acceptable. |
| `portability-avoid-pragma-once` | 37 | False positive for an MSVC-only project. |
| `bugprone-empty-catch` | 6 | Intentional, reviewed below. |
| `bugprone-invalid-enum-default-initialization` | 5 | D3D structs filled by API calls before use. |
| `performance-no-int-to-ptr` | 3 | Win32 callback LPARAM idiom. Inapplicable. |
| `bugprone-switch-missing-default-case` | 1 | Deliberate fallthrough to `DefWindowProcW`. |
| `bugprone-unhandled-code-paths` | 1 | Same switch. |
| `bugprone-use-after-move` | 0 | **Fixed.** |
| `performance-*` (move, vector, value-param) | 6 | Minor. |

### Fixed

`render_graph.h` decoded the first cubemap face with a conditional
`std::move(first)` inside the loop that also reassigned it. The move happened
exactly once so this was not a live defect, but the shape is fragile and reads as
a use-after-move. The first face is now moved out before the loop and the loop
only decodes the remaining faces.

`performance_win.h` zero-initialised `QUERY_USER_NOTIFICATION_STATE`, which has
no zero-value enumerator. The value is only read after a successful call, so no
behaviour changed; it now initialises to `QUNS_ACCEPTS_NOTIFICATIONS` so the
variable is meaningful in a debugger.

### Reviewed and accepted

The six empty catches sit on paths where malformed or absent external metadata
must not interrupt a scan: Steam library manifests, the appinfo cache, and the
optional HDR probe. Each converts a parse failure into "not present", which is
the intended outcome. Two already carried a comment, which tidy still reports
because the statement body is empty. They are recorded here rather than silenced
with `NOLINT`.

`D3D11_SHADER_INPUT_BIND_DESC`, `D3D11_SAMPLER_DESC` and the shader reflection
enums flagged as invalid-zero are all either filled by an API call before use or
fully assigned field by field, including `MaxLOD`, `MaxAnisotropy` and
`ComparisonFunc`.

The three integer-to-pointer casts are `LPARAM` to pointer conversions in
`EnumMonitorsProc`, `EnumWindowsProc` and `WM_POWERBROADCAST`. That is the
documented Win32 callback contract and cannot be expressed otherwise.

`main.cpp` switches on a window message with no default and falls through to
`DefWindowProcW`, which is the correct pattern.

## Limitations

Cppcheck is not installed, so the complementary analyser is UNAVAILABLE and the
programmatic coverage rests on clang-tidy and the compiler.

ASan cannot run against this project as built: the objects are MSVC `/MT` and
clang's ASan runtime does not link into that mix. The audit stage reports SKIP
with that reason.

clang-tidy runs over `src/` only. `tests/` is compiled by the syntax stage and
exercised by the gate.

No static analysis establishes visual or runtime correctness. It cannot find a
wrong constant, a mis-ordered composition call, or a shader that renders nothing.

## Policy

Warnings are recorded, not silenced. New errors fail the quick stage. Existing
warnings are counted and classified, never suppressed with `NOLINT` to obtain a
green report.

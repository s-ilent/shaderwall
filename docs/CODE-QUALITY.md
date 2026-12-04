# Code quality and static analysis

Verification for ShaderWall is reproducible and offline. No stage adds a runtime dependency.

## Entry point

```
verify --quick        git hygiene, formatting, syntax, clang-tidy on src
verify --full         quick plus build, validators and the release gate
verify --audit        cppcheck, MSVC /analyze, ASan capability probe
verify --fix-format   apply clang-format in place, whitespace only
```

`verify.cmd` enters the real MSVC environment through `SHADERWALL_VCVARS` and puts LLVM on `PATH`. `tools/verify.py` holds the logic and can be run directly once the environment is set. `--json PATH` writes machine-readable results.

Every stage reports PASS, FAIL, SKIP or UNAVAILABLE. A missing tool is UNAVAILABLE and never counts as a pass. Any FAIL makes the process exit nonzero.

## Tools

| Tool | Version | Use |
|---|---|---|
| MSVC | 19.44.35229 | `cl /Zs` syntax and semantics from the real build. |
| clang-format | 23.1.5 | Formatting check over the whole tree. |
| clang-tidy | 23.1.5 | `bugprone`, `performance`, `portability`, `clang-analyzer` and selected `misc` checks on `src`. |
| Cppcheck | not installed | The audit stage reports UNAVAILABLE. |
| MSVC `/analyze` | via `cl` | Audit stage. |
| dxc, fxc, glslang | Vulkan SDK 1.4.363.0 | Shader validation stays in the release gate. |

`tools/verify.py` generates `build/compile_commands.json` from the flags the build actually uses, through clang-cl, so tidy sees the real defines and include paths.

## Configuration

`ColumnLimit: 0`, no include sorting and no reflow: the formatting commit is whitespace only across 90 files. `.clang-tidy` enables `clang-analyzer-*`, `bugprone-*`, `performance-*`, `portability-*`, `misc-include-cleaner` and `misc-definitions-in-headers`. Four `bugprone` checks are disabled where they fire continuously on idiomatic code: `easily-swappable-parameters`, `narrowing-conversions`, `implicit-widening-of-multiplication-result` and `reserved-identifier`. Modernization, readability and the Core Guidelines families are deliberately excluded.

## Findings

Counts are from the initial audit over four translation units: 842 warnings before remediation, 839 after. They are recorded, not enforced, and drift with new code.

| Check | Count | Assessment |
|---|---|---|
| `misc-include-cleaner` | 160 | Header-only design; declarations arrive transitively. Not defects. |
| `bugprone-signed-bitwise` | 52 | Win32 flag arithmetic. Acceptable. |
| `portability-avoid-pragma-once` | 37 | False positive for an MSVC-only project. |
| `bugprone-empty-catch` | 6 | Intentional; see below. |
| `bugprone-invalid-enum-default-initialization` | 5 | D3D structs filled by an API call before use. |
| `performance-no-int-to-ptr` | 3 | Win32 callback `LPARAM` idiom. Inapplicable. |
| `bugprone-switch-missing-default-case` | 1 | Deliberate fallthrough to `DefWindowProcW`. |
| `bugprone-unhandled-code-paths` | 1 | Same switch. |
| `bugprone-use-after-move` | 0 | Fixed. |
| `performance-*` (move, vector, value parameter) | 6 | Minor. |

### Fixed

`render_graph.h` decoded the first cubemap face with a conditional `std::move(first)` inside the loop that also reassigned it. The move happened once, so it was not a live defect, but the shape read as a use-after-move. The first face is now moved out before the loop, which decodes only the remaining faces.

`performance_win.h` zero-initialised `QUERY_USER_NOTIFICATION_STATE`, which has no zero enumerator. The value is read only after a successful call, so behaviour did not change; it now initialises to `QUNS_ACCEPTS_NOTIFICATIONS` so the variable is meaningful in a debugger.

### Reviewed and accepted

The six empty catches cover malformed or absent external metadata: Steam library manifests, the appinfo cache and the optional HDR probe. Each converts a parse failure into "not present", which is the intended outcome. Two already carried comments; tidy still reports the empty statement body. They are recorded here rather than silenced with `NOLINT`.

`D3D11_SHADER_INPUT_BIND_DESC`, `D3D11_SAMPLER_DESC` and the reflection enums flagged as invalid-zero are either filled by an API call before use or assigned field by field, including `MaxLOD`, `MaxAnisotropy` and `ComparisonFunc`. The three integer-to-pointer casts are `LPARAM` to pointer conversions in `EnumMonitorsProc`, `EnumWindowsProc` and `WM_POWERBROADCAST`, the documented Win32 callback contract. `main.cpp` switches on a window message with no default and falls through to `DefWindowProcW`, which is correct.

## Limitations

- Cppcheck is not installed, so the complementary analyser is UNAVAILABLE; coverage rests on clang-tidy, MSVC `/analyze` and the compiler.
- ASan cannot link into this project as built: objects are MSVC `/MT` and clang's ASan runtime does not mix with that.
- clang-tidy runs over `src` only. `tests` is compiled by the syntax stage and exercised by the gate.
- No static analysis establishes visual or runtime correctness. It cannot find a wrong constant, a mis-ordered composition call or a shader that renders nothing.

## Policy

Warnings are recorded and classified, never suppressed with `NOLINT` to obtain a green report. New errors fail the quick stage. Formatting changes stay in their own commit with no functional edit.

## References

- [verify.cmd](../verify.cmd)
- [tools/verify.py](../tools/verify.py)
- [.clang-format](../.clang-format)
- [.clang-tidy](../.clang-tidy)
- [AGENTS.md](../AGENTS.md)
- [docs/RELEASE-GATES.md](RELEASE-GATES.md)

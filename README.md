# ShaderWall 0.3 — offline GLSL candidate

Native C++17 Win32 / D3D11 / DirectComposition wallpaper host. No browser, network client, GUI toolkit, installer, service or registry changes. The 0.2 renderer, pacing, timing query ring, NVML provider, benchmark schedule and statistical calculations are carried forward; see `README-0.2.md` for the original detailed documentation (its old validation status is historical).

## Baseline and scope

0.1 was tested on the user's Windows 11 / RTX 3090 Ti / Dell S3225QC: correct 4K window geometry and raised-desktop z-order, accurate 20 presents/s, hot reload, clean 10-minute exit and suspend/resume. The user observed low GPU usage. Codex subsequently validated 0.2 **without changing source**: D3D11 timing, NVML device match, renderer recreation, resident suspend, CSV/JSON agreement, cancellation and no-telemetry mode. Mean GPU draw times were 0.0245 ms solid and 0.0256 ms aurora at 1920×1080 internal / 20 FPS in the smoke test. Board power was inconclusive due to idle drift (up to approximately ±14 W); no power-saving claim follows. Long idle benchmark/sweep, independent pause triggers, visual correctness and desktop interaction remain unverified.

0.3 adds `.glsl`, `.json`, `.dxbc` input, external compiler, content-addressed cache, benchmark bytecode snapshots and separate pause reason logs. HLSL is still supported via the original D3DCompile path. There is no compilation service or tool process between edits. Multipass, texture channels, input/audio, HDR, screensaver, Explorer recovery and Linux wallpaper backend are not in this version.

## Build and ordinary HLSL mode

Extract into a separate folder; keep 0.2 and its executable. In x64 Native Tools Command Prompt for Visual Studio:

```bat
build.cmd
ShaderWall.exe --preview --seconds 15
ShaderWall.exe --shader shaders\aurora.hlsl --fps 20 --scale 0.5
```

No external compiler or Python is required for HLSL or precompiled DXBC. Quit other wallpaper engines before validation. `--list` enumerates monitor indices. `--stats` is optional; the renderer/telemetry instrumentation defaults remain unchanged.

## GLSL compiler tools (only for source loads/edits)

Install Python 3.9+ and the native executable versions of glslangValidator (Khronos glslang), SPIRV-Cross and FXC (Windows SDK, shader model 5.0). The Vulkan SDK normally supplies the first two tools; they are also available from upstream builds. Use FXC rather than DXC: D3D11 uses SM5 DXBC, not SM6 DXIL. No bundled binaries or automatic downloads. Sources: https://github.com/KhronosGroup/glslang, https://github.com/KhronosGroup/SPIRV-Cross, https://learn.microsoft.com/en-us/windows/win32/direct3dtools/dx-graphics-tools-fxc-syntax.

Set PATH to include the tool executables, or set explicit paths to trusted executable files. For example in CMD, substituting actual locations:

```bat
set "SHADERWALL_PYTHON=C:\Python313\python.exe"
set "SHADERWALL_GLSLANG=C:\VulkanSDK\<version>\Bin\glslangValidator.exe"
set "SHADERWALL_SPIRV_CROSS=C:\VulkanSDK\<version>\Bin\spirv-cross.exe"
set "SHADERWALL_FXC=C:\Program Files (x86)\Windows Kits\10\bin\<version>\x64\fxc.exe"
```

`SHADERWALL_PYTHON` must be absolute if set; otherwise the host resolves python.exe from PATH. `tools/compile_shader.py` must be beside the executable under `tools/`. The compiler subprocess runs without a shell in a kill-on-close job; each tool has a 45 s timeout and the host has a 180 s timeout. Compilation is synchronous at load/reload; the previous valid frame remains displayed while compiling. Ctrl+C cancels the process tree; a failed reload preserves the last shader. Windows job assignment restrictions may prevent launching the helper in some host environments; use standalone precompilation in that case. Use trusted local shaders/tools only: arbitrary shader code is not sandboxed for GPU execution, and a pathological shader can cause GPU stalls/TDR.

```bat
ShaderWall.exe --shader shaders\aurora.glsl --fps 20 --scale 0.5
ShaderWall.exe --shader shaders\aurora.json --preview --seconds 15
```

The compiler performs GLSL 450 Vulkan semantics → SPIR-V 1.0 → HLSL SM5 → FXC ps_5_0. The wrapper flips the vertical pixel coordinate exactly once to provide Shadertoy lower-left `fragCoord` with pixel centers. Outputs are clamped to SDR and opaque, just like 0.2 HLSL. The `.glsl` format is a Shadertoy snippet with `mainImage`, not a complete GLSL fragment program. `#version`, `#extension`, `#include`, and sampler channels are unsupported. JSON accepts a single exported shader (direct object, `Shader` wrapper or one-element list) with one `image` and optional `common` pass; any input or additional render pass is explicitly rejected. No remote import/API key needed.

### Precompile for minimal runtime

```bat
python tools\compile_shader.py shaders\aurora.glsl -o aurora.dxbc
ShaderWall.exe --shader aurora.dxbc --fps 20 --scale 0.5
```

Use the same helper for `.json`. The `.dxbc` path invokes no external process, even on reload; regenerate its file offline to update. Compiler output includes reflection, which must not be stripped. D3DReflect rejects resources other than b0/b1 constant buffers and sizes exceeding the documented ABI; CreatePixelShader validates actual bytecode. This is not a general-purpose arbitrary DXBC ABI verifier.

Cache: `%LOCALAPPDATA%\ShaderWall\compiler-v1` on Windows, `$XDG_CACHE_HOME/ShaderWall/compiler-v1` or `~/.cache/ShaderWall/compiler-v1` elsewhere. Keys include the exact wrapped GLSL, compiler script content and SHA-256 of each compiler executable plus its resolved path. Cache writes and output replacement are atomic; failed compilation leaves the previous output untouched. Identical GLSL and JSON bodies share a cache key. Source loads still require Python and installed compilers even on cache hits, to compute the key; use `.dxbc` for dependency-free operation. Shared library/DLL changes are not fingerprinted, so purge the cache after tool updates that only change DLLs. To force rebuild use `--no-cache` in the standalone tool; to invalidate a corrupt structurally plausible DXBC cache entry, remove the cache directory. No cache eviction policy in 0.3.

```bat
python tools\compile_shader.py shaders\aurora.glsl --translate-only -o generated.hlsl
python tools\compile_shader.py shaders\aurora.glsl --wrap-only -o wrapped.frag
python tools\compile_shader.py --help
```

`--translate-only` is diagnostic HLSL with a complete PS entry point, not a ShaderWall HLSL snippet. `--wrap-only` needs no shader tools. The Linux compiler can perform these two steps; FXC and the wallpaper host are Windows-specific.

## Uniform ABI

| GLSL name | Behaviour |
|---|---|
| iResolution | Internal resolution (width,height,1), not output resolution |
| iTime | Active animation time; frozen while paused |
| iTimeDelta | Active frame interval, zero at initial frame |
| iFrame | Integer frame count, starts at zero |
| iFrameRate | Reciprocal of current iTimeDelta, or zero at first frame |
| iDate | Local year, zero-based month, day, seconds since midnight including fractions |
| iMouse | Zero vector, no click or cursor input yet |
| iChannelTime / iChannelResolution | Zero arrays |
| iSampleRate | Zero, no audio |

b0 has 32 bytes: width/height/aspect/time at offsets 0/4/8/12, delta at 16, **uint32 frame bits** at 20, padding at 24/28. The GLSL wrapper uses two vec4s and bitcasts the frame bits back to uint before converting to int. b1 has optional float4 date at offset 0 (allocated/updated only when shader reflection reports b1). The original HLSL header and vertex shader are unchanged. `shaders/abi-test.glsl` tests all uniforms and coordinate orientation; `gradient.hlsl` and `gradient.glsl` provide equivalent source for GPU cost comparison.

## Benchmarks and suspension diagnostics

Use the 0.2 workflow (see historical README). Source GLSL/JSON is translated once before benchmarking. The frozen bytecode is used for all active/resident phases and all sweep configurations; editing the original source during benchmarking cannot change the workload. Report version is 0.3. In addition to CSV/JSON, the exact input is saved as `*-shader.<extension>`; GLSL/JSON also writes `*-compiled.dxbc`. All outputs go to CWD by default. Precompiled inputs save the exact binary under `*-shader.dxbc`. The solid baseline continues to use built-in HLSL.

```bat
ShaderWall.exe --shader shaders\gradient.hlsl --benchmark --repeat 1 --phase-seconds 12 --warmup 3 --no-telemetry --output hlsl-smoke
ShaderWall.exe --shader shaders\gradient.glsl --benchmark --repeat 1 --phase-seconds 12 --warmup 3 --no-telemetry --output glsl-smoke
```

Short smoke tests are for counts/timing, not power conclusions. Compare GPU draw statistics on the same monitor, resolution, rate and temperature; run longer quiet bracketing for power. Pause transitions now log all active reasons (`display-off`, `session-lock`, `foreground-covered`) independently of the existing rendering/paused transitions. The 0.2 live stats initialization transient is still present.

## Tests and handoff for Codex

Local evidence (Linux): 18 Python tests (mock tool outputs, not actual shader compilation), 5 portable pacing assertions, 18 metrics/phase assertions, synthetic report JSON/CSV consistency, `--wrap-only` on ABI fixture and byte-identical wrapper output for Aurora GLSL/JSON. glslang/SPIRV-Cross/FXC were not installed and package downloads were unavailable; actual compiler pipeline, Windows build, WARP and GPU rendering are **not validated here**. No fake compiler artifacts included.

1. Preserve exact validated 0.2 source/executable. Record 0.3 SHA256, tool versions/paths and `/W4` build output. Build 0.3 with `build.cmd`; run HLSL preview and bounded wallpaper regression before using GLSL tools.
2. Install or locate Python/glslang/SPIRV-Cross/FXC with user's approval as appropriate. Run `validate_glsl.cmd` from x64 Native Tools prompt. It executes portable tests, compiles the ABI fixture with real tools bypassing cache, builds a WARP off-screen D3D11 test, and compares 32 pixels / 128 channels to expected CPU values within ±1 UNORM code. This is readback of an application-owned 8×4 render target, **not desktop capture**. It exercises orientation, iFrame bitcast, b0/b1 offsets, and fixed-zero unsupported input uniforms. Verify aurora GLSL and JSON return identical DXBC, second is a cache hit, and gradient compiles. Inspect generated HLSL bindings and input semantics if anything fails.
3. Test GLSL, JSON, precompiled DXBC and HLSL with `--preview --seconds 15` and bounded desktop mode. Test `.glsl` and `.json` hot reload with valid/invalid edits, and `.dxbc` reload including invalid blob; previous valid shader retained. Verify no compiler process remains after successful load or failed load/cancellation. Run `.dxbc` with Python/compiler paths unavailable (e.g. clear explicit env vars and use a test PATH; retain system paths); confirm no child process. Check compiler failure on missing tool and unsupported inputs. Test a path containing spaces and Unicode.
4. Run both smoke commands above; compare source snapshots, DXBC snapshots, present counts and query counts. Ensure no compiler launches inside measured benchmark phases. Check ordinary no-stats mode does not load NVML/CUDA. Longer repeated power benchmarks and sweep only on quiet desktop; preserve raw reports and do not infer a power win from noise.
5. Use bounded run to test pause transitions and report actual causes where controllable. User must verify icons/taskbar/Win+D and visual output; do not capture desktop. Record lock/display-off separately if user authorizes testing. No claims about visual appearance from off-screen fixture or window geometry.
6. Fix concrete defects found, preserve architecture, return modified source, build logs, ABI output and raw reports. Do not add multipass, textures, or unrelated features in this validation pass.

## Files

`main.cpp` is the 0.2 host with narrowly scoped source loading, optional date buffer, benchmark snapshots and pause logging changes. `shader_source.h` is the Windows adapter. `tools/compile_shader.py` is the independent offline compiler/cache. `tools/test_compiler.py` exercises parser/wrapper/cache orchestration with synthetic stages. `shader_abi_test.cpp` and `validate_glsl.cmd` are the real Windows validation path. `README-0.2.md` retains the historical benchmark documentation.

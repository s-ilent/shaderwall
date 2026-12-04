# Compatibility matrix — 0.6.1-rc1

This is a release-preparation inventory, not a claim of new Windows validation.
Prior results are from the user's Codex reports. Codex reported 0.6 passed its Windows validation unchanged. This does not certify the 0.6.1 changes.

## Platform

| Target | Status |
|---|---|
| Windows 11 x64, RTX 3090 Ti | Prior 0.1–0.6 reports pass core rendering and off-screen validators; 0.6.1 pending |
| Windows 10 x64 | Target for testing; no claim of working desktop embedding or all API paths |
| AMD and Intel GPUs | Intended D3D11 compatibility; hardware tests pending |
| WARP | Prior GLSL, multipass, HDR readback verified; 0.6.1 corpus creation pending |
| ARM64 / 32-bit | Not built or supported by this release package |
| Linux / macOS | No renderer yet |
| Hybrid GPUs / multiple adapters | 0.6 adapter-aware architecture; end-to-end tests pending |
| Mixed HDR/SDR, multiple monitors | 0.6 dual-output Dell HDR/Spectrum SDR passed; 0.6.1 pending |
| Cloned displays, mixed DPI, negative coordinates | Explicit validation needed |

A Windows version number alone does not guarantee Progman/WorkerW behavior. Desktop attachment
uses undocumented shell behavior; recovery fails safely rather than creating a foreground overlay.
No unsupported Windows minimum build is asserted. No dependency on NVIDIA for normal rendering.
Optional NVML/CUDA telemetry may be unavailable; missing readings are null, not zero.

## Shader formats

| Input | Status / restriction |
|---|---|
| HLSL SM5 `mainImage` | Native, final RGB clamp for SDR |
| GLSL `mainImage` | Offline glslang/SPIRV-Cross/FXC; no standalone channel bindings |
| Shadertoy JSON | Direct for Image + optional Common, no channels |
| JSON with buffers, textures or cubemaps | Explicit packer and local asset map; SWP/SWPH |
| Precompiled DXBC | ShaderWall ABI, reflection required; HDR interpretation explicit |
| SWP1/SWPH | Self-contained compiled graph, matching SDR/HDR mode required |
| Common, Buffer A–D, Image | Supported; graph validation previously passed |
| Texture inputs | WIC-decoded assets, declared filtering/wrap/flip/sRGB |
| Feedback/mipmaps | Supported with allocated history where needed |
| Audio, keyboard, video, webcam, 3D textures, sound/cubemap output passes | Unsupported |
| Live mouse | Stubbed zero, not full Shadertoy behavior |
| `#include`, `#version`, `#extension` in snippets | Rejected by wrapper; no arbitrary standalone GLSL programs |
| Physical luminance and gamut | Unverified; compositor and panel differ from encoded scRGB values |

SDR uses gamma-encoded RGB; HDR final output must intentionally emit linear scRGB (1.0 neutral =
80 nominal nits). Existing SDR sources do not become HDR simply by changing a flag.
The GLSL pipeline is not a full WebGL implementation. Matrix/array overloads, derivatives, GLSL
precision, nonstandard extensions and API-specific sampling deserve per-shader verification.

## Corpus workflow

`tools/corpus_check.py` audits local `.glsl` and Shadertoy `.json` files recursively. Keep assets in a
separate directory or name JSON asset maps `<shader-stem>.assets.json` adjacent to the shader.
Asset paths are relative to that map; no downloads are performed. The report records input/asset
hashes, pass counts and each outcome. Use a fresh output directory outside the corpus.

```bat
python tools\corpus_check.py compatibility --out ..\corpus-audit
python tools\corpus_check.py compatibility --out ..\corpus-compiled --compile
```

Status `wrapper-ready` means input structure accepted, not successful compilation. `compiled` means
real compiler chain produced structurally plausible DXBC, not visual equivalence. `unsupported`
means an unsupported pass/channel was recognized. `input-error` includes malformed files and
missing assets; `compile-failed` is a real toolchain or packaging failure. Logs are retained per input.
The `--hdr` option interprets the whole corpus as authored HDR; only use it on known HDR sources.
For visual/ABI validation use the existing WARP readback fixtures. The corpus probe merely creates
pixel shader objects, and does not submit untrusted draws.

For the user's Strata library use the included `tools/strata_audit.py` (Python 3.11+):

```powershell
python tools/strata_audit.py "$env:APPDATA\strata\strata-library" --out ..\strata-audit --all --compile
```

This is a local single-pass importer/audit, not a universal Strata package converter. Texture/audio/
feedback bindings are flagged. Attribution and source hashes are recorded; third-party shaders are
not bundled or relicensed. Static detection is advisory only, not a runtime scheduling decision.

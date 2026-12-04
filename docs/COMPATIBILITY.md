# Compatibility

Supported platforms, inputs and known gaps for ShaderWall 0.17.0. This page records what has been reported or exercised; it is not a certification.

## Platform

| Target | Status |
|---|---|
| Windows 11 x64, RTX 3090 Ti | Core rendering, dual-output HDR/SDR and the offscreen validators reported passing through 0.11. 0.17.0 is covered by the offscreen gate only. |
| Windows 10 x64 | Build target. Desktop embedding and the shell-dependent paths have not been tested. |
| AMD and Intel GPUs | Intended D3D11 compatibility; no hardware tests reported. |
| WARP | Used by the validators for offscreen draw, readback and shader creation. |
| Hybrid GPUs / multiple adapters | One device and immediate context per adapter. End-to-end tests are outstanding. |
| Mixed HDR/SDR, multiple monitors | Dual-output reported passing at 0.11. Current mixed-mode behaviour needs a supervised run. |
| Cloned displays, mixed DPI, negative coordinates | Not validated. |
| ARM64, 32-bit Windows | Not built or supported. |
| Linux, macOS | No renderer. |

Desktop attachment uses the undocumented `Progman`/`WorkerW` shell behaviour. A Windows version number alone does not guarantee it works. When the host cannot be validated, ShaderWall fails the attachment instead of creating a foreground overlay. No minimum Windows build is asserted.

Optional telemetry is limited to adapter memory and timing queries through Windows APIs. Missing readings are reported as unavailable, not as zero.

## Shader formats

| Input | Status and restriction |
|---|---|
| HLSL SM5 `mainImage` | Native. SDR path clamps the final RGB value. |
| GLSL `mainImage` | Offline glslang/SPIRV-Cross/fxc translation. No standalone channel bindings. |
| Shadertoy JSON | Direct for Image plus optional Common; no channels. |
| JSON with buffers, textures or cubemaps | Requires the packer and a local asset map; produces SWP/SWPH. |
| Precompiled DXBC | ShaderWall ABI with reflection required. HDR interpretation is explicit. |
| SWP1 / SWPH | Self-contained compiled graph. The package mode must match the output mode. |
| Common, Buffer A–D, Image | Supported and covered by the graph validator. |
| Texture inputs | WIC-decoded assets with declared filtering, wrap, flip and sRGB. |
| Feedback and mipmaps | Supported, with allocated history where required. |
| Audio, keyboard, video, webcam, 3D textures, sound or cubemap output | Unsupported. |
| Live mouse | Stubbed to zero; not full Shadertoy behaviour. |
| `#include`, `#version`, `#extension` in snippets | Rejected by the wrapper. Arbitrary standalone GLSL programs are not accepted. |
| Physical luminance and gamut | Unverified. Compositor output and panel response differ from encoded scRGB values. |

SDR output is gamma-encoded RGB. HDR output must intentionally emit linear scRGB, where 1.0 is nominally 80 nits. An SDR shader does not become an HDR shader because the output mode changed.

The GLSL pipeline is not a full WebGL implementation. Matrix and array overloads, derivatives, GLSL precision, nonstandard extensions and API-specific sampling need per-shader verification.

## Corpus workflow

`tools/corpus_check.py` audits local `.glsl` and Shadertoy `.json` files recursively. Keep assets in a separate directory, or name the asset map `<shader-stem>.assets.json` next to the shader. Asset paths are relative to that map and nothing is downloaded.

```bat
python tools\corpus_check.py compatibility --out ..\corpus-audit
python tools\corpus_check.py compatibility --out ..\corpus-compiled --compile
```

Report statuses have fixed meanings:

| Status | Meaning |
|---|---|
| `wrapper-ready` | Input structure accepted; compilation not attempted or not required. |
| `compiled` | The compiler chain produced structurally plausible DXBC, not visual equivalence. |
| `unsupported` | An unsupported pass or channel was recognised. |
| `input-error` | Malformed input or a missing asset. |
| `compile-failed` | A real toolchain or packaging failure. |

Logs and asset hashes are kept per input. Use `--hdr` only on a corpus authored for HDR. The corpus probe creates pixel shader objects on WARP and submits no untrusted draws; visual and ABI checks belong to the validators.

For a local Strata library, `tools/strata_audit.py` imports and audits single-pass entries:

```powershell
python tools\strata_audit.py "$env:APPDATA\strata\strata-library" --out ..\strata-audit --all --compile
```

It is not a general Strata converter. Texture, audio and feedback bindings are flagged, source hashes are recorded, and third-party shaders are neither bundled nor relicensed. Static detection in the audit is advisory and does not drive runtime scheduling.

## References

- [tools/corpus_check.py](../tools/corpus_check.py)
- [tools/strata_audit.py](../tools/strata_audit.py)
- [src/display_controls.h](../src/display_controls.h)
- [docs/RELEASE-GATES.md](RELEASE-GATES.md)
- [docs/STATIC-SHADERS.md](STATIC-SHADERS.md)

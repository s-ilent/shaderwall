# Compatibility

Supported platforms, inputs and known gaps. Records what has been reported or exercised; it is not a certification.

## Platform

| Target | Status |
|---|---|
| Windows 11 x64, RTX 3090 Ti | Core rendering, dual-output HDR/SDR and the offscreen validators reported passing through 0.11. Later releases are covered by the offscreen gate only. |
| Windows 10 x64 | Build target. Desktop embedding and the shell-dependent paths have not been tested. |
| AMD and Intel GPUs | Intended D3D11 compatibility; no hardware tests reported. |
| WARP | Used by the validators for offscreen draw, readback and shader creation. |
| Hybrid GPUs / multiple adapters | One device and immediate context per adapter. End-to-end tests are outstanding. |
| Mixed HDR/SDR, multiple monitors | Dual-output reported passing at 0.11. Current mixed-mode behaviour needs a supervised run. |
| Cloned displays, mixed DPI, negative coordinates | Not validated. |
| ARM64, 32-bit Windows | Not built or supported. |
| Linux, macOS | No renderer. |

Desktop attachment uses the undocumented `Progman`/`WorkerW` shell behaviour. A Windows version number alone does not guarantee it works. When the host cannot be validated, ShaderWall fails the attachment instead of creating a foreground overlay. No minimum Windows build is asserted.

Optional telemetry uses NVML and CUDA driver queries where available. Missing readings are reported as unavailable, not as zero.

## Shader formats

| Input | Status and restriction |
|---|---|
| HLSL SM5 `mainImage` | Native. Host-generated Image colour transform. |
| GLSL `mainImage` | Offline glslang/SPIRV-Cross translation, then HLSL through the shipped compiler. No standalone channel bindings. |
| Shadertoy JSON | Direct for Image plus optional Common; no channels. |
| JSON with buffers, textures or cubemaps | Requires the packer and a local asset map; produces SWP7 or SWP8 (for declared inputs). |
| Precompiled DXBC | ShaderWall ABI with reflection required. Authored colour cannot be inferred from raw bytecode. |
| SWP7 | Self-contained compiled graph. Authored colour is independent of display mode. |
| SWP8 | SWP7 graph records plus a bounded parameter, preset and cursor schema; import configurable GLSL through the packer. |
| Common, Buffer A–D, Image | Supported and covered by the graph validator. |
| Texture inputs | WIC-decoded assets with declared filtering, wrap, flip and sRGB. |
| Feedback and mipmaps | Supported, with allocated history where required. |
| Audio, keyboard, video, webcam, 3D textures, sound or cubemap output | Unsupported. |
| Live mouse | Explicit `@shaderwall cursor` in native HLSL or SWP8; opt-in per desktop assignment. Legacy `iMouse` remains zero. |
| `#include`, `#version`, `#extension` in snippets | Rejected by the wrapper. Arbitrary standalone GLSL programs are not accepted. |
| Physical luminance and gamut | Unverified. Compositor output and panel response differ from encoded scRGB values. |

Unmarked Image output is sRGB Rec.709 SDR. `// @shaderwall hdr` declares linear Rec.709 HDR with 1.0 at reference white. ShaderWall owns tone mapping and presentation encoding.

Image passes may declare `// @shaderwall encoding linear` for linear Rec.709 SDR, or add `// @shaderwall gamut rec2020` / `// @shaderwall gamut display-p3` to an HDR declaration. The default gamut is Rec.709. Wide-gamut HDR uses a single 33³ LUT with a Rec.2020 input domain; P3 is converted into that domain. Output encoding is host-owned. Wide-gamut HDR is opt-in pending visual review, especially on SDR targets. SDR-authored wide gamut is not yet supported.

The GLSL pipeline is not a full WebGL implementation. Matrix and array overloads, derivatives, GLSL precision, nonstandard extensions and API-specific sampling need per-shader verification.

## Input colour expectations

In a Shadertoy JSON export, put optional declarations at the top of the pass source:

```glsl
// @shaderwall channel0 linear
// @shaderwall channel1 data
```

| Expectation | Sampled values |
|---|---|
| `linear` | Decode an sRGB-encoded image or cubemap to linear Rec.709 before filtering. Alpha is unchanged. |
| `srgb` | Sample the stored encoded colour values without transfer conversion. |
| `data` | Sample raw normalized image values or numeric buffer data without colour conversion. |
| Omitted | Preserve the export's existing sampler settings. |

These declarations describe the sampled representation, not a texture storage format. An explicit declaration overrides the Shadertoy sampler's `srgb` flag for images and cubemaps. The asset map, filter, wrap and vertical flip are unchanged. A file used with different decoding expectations gets separate asset views/resources under the existing asset cache rules. Images are assumed to contain sRGB/Rec.709 colour when decoding; arbitrary embedded ICC profiles, linear HDR file formats and colour conversion of numeric buffers are not supported by this declaration. Buffer channels accept only `data` or no declaration. Common source, absent channels and standalone source without channel bindings cannot declare a channel expectation. Intermediate pass output is never automatically colour converted.

The package asset flags carry this decoding choice. Repack a shader after adding or changing its header.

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

Logs and asset hashes are kept per input. Authored HDR is declared in each Image source, not via a compiler or corpus flag. Corpus report schema 2 records `authored_hdr` per accepted input. The corpus probe creates pixel shader objects on WARP and submits no untrusted draws; visual and ABI checks belong to the validators.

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

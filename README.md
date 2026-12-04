# ShaderWall 0.4-HDR candidate

An isolated HDR extension of the exact distributed 0.4 source candidate (archive SHA-256 `6f833ca159a2aac61116df9b473febe8cf547d7153c700572f2f426e5a37473c`). The original 0.4 archive remains untouched. **0.4 validation and this Windows HDR validation are pending.** Apply any concrete 0.4 validation fixes before merging these changes. See `README-0.4.md` for inherited features and use.

## Quick start

Build with `build.cmd` in an x64 Native Tools Command Prompt for Visual Studio. Windows HDR must already be active on the selected display. ShaderWall never changes OS HDR, display modes or registry settings.

```bat
ShaderWall.exe --list
ShaderWall.exe --hdr-info --monitor 0
ShaderWall.exe --hdr --fps 20 --scale 0.5
```

The default HDR shader is `shaders/hdr-aurora.hlsl`, a dark moving aurora with narrow highlights. `--hdr-info` prints DXGI output properties and exits without creating a wallpaper window or a rendering device. Reported min/max/full-frame luminances are driver/OS data, not calibrated measurements of actual output.

For a deliberately short, user-supervised test of five small neutral patches (40, 80, 200, 400, 1000 nominal nits):

```bat
ShaderWall.exe --hdr --shader shaders\hdr-test.hlsl --seconds 15 --fps 10
```

Do not leave the diagnostic pattern on an OLED. This is a visual test, not an HDR calibration procedure. Use a suitable meter for physical output validation. Avoid large bright static regions. Ordinary custom shaders are not brightness-limited by the host.

## Colour contract

`--hdr` is explicit native HDR authoring mode, **not** an SDR enhancement switch. Shader `mainImage` emits linear scRGB (linear Rec.709/sRGB primaries and D65, extended range). Neutral RGB `(1,1,1)` corresponds to 80 nominal nits when Windows HDR is active. For a neutral value, divide the desired nits by 80: 100 nits -> 1.25, 200 -> 2.5, 400 -> 5, 1000 -> 12.5. For arbitrary RGB, luminance is 80 times the linear Rec.709 luminance dot product; these are not per-channel absolute nits. Values above 1 and negative components can encode HDR/wide gamut, subject to display gamut mapping. Return finite values within FP16 range. The wrapper forces output alpha to one for an opaque wallpaper but does not saturate HDR RGB. There is no automatic gamut mapping, tone mapping, SDR white scaling, peak brightness clamp, PQ encoding or HDR10 metadata. DWM performs output conversion; physical luminance depends on the display, Windows calibration, ABL, and tone mapping.

```hlsl
void mainImage(out float4 c, float2 p) {
    // 200-nit neutral highlight in the upper-left corner of a dim background.
    float2 uv = p / iResolution.xy;
    c = float4((uv.x < .05 && uv.y > .95) ? float3(2.5,2.5,2.5) : float3(.01,.01,.01), 1);
}
```

Do not feed existing SDR Shadertoy output directly to HDR mode unless you intentionally reinterpret it as linear. Existing SDR wallpapers should omit `--hdr` even when Windows HDR is on, so Windows can manage their SDR appearance. To intentionally lift SDR content in a new HDR shader, decode sRGB to linear before scaling by desired SDR white / 80. Do not apply sRGB or PQ OETF to linear scRGB output.

## File formats

- Native HLSL: `--hdr --shader path.hlsl` selects an unclamped final wrapper. Omitting `--hdr` retains the original SDR wrapper byte-for-byte.
- GLSL or single-pass Shadertoy JSON: `--hdr --shader path.glsl` or `.json` passes the HDR option to the existing compiler. Compiler cache keys include the wrapper, so SDR and HDR cannot share incompatible compiled output. Updating the compiler implementation will invalidate older cache keys once.
- Offline DXBC: `python tools\compile_shader.py path.glsl --hdr -o path.dxbc`, then `ShaderWall.exe --hdr --shader path.dxbc`. Bare DXBC is not self-describing; the user must select the matching output mode. Legacy compiled bytecode cannot be unclamped by switching the swapchain. The loader cannot reliably infer the encoding from reflection.
- Graph: `python tools\pack_wallpaper.py authored-hdr.json --hdr --assets assets.json -o hdr.swp`, then `ShaderWall.exe --hdr --shader hdr.swp`. If there are no external textures, omit `--assets`. The HDR package magic is `SWPH`; legacy `SWP1` remains SDR. Mode mismatches are rejected (also on hot reload). Buffer A-D code and RGBA32F surfaces are unchanged; only the final Image output wrapper differs. Packages still need no compiler tools at runtime. Imported image assets remain RGBA8 or RGBA8 sRGB; native EXR/RGBE/HDR asset decoding is outside this change.

## Presentation and overhead

HDR uses the existing DirectComposition flip-sequential swapchain with two buffers and frame latency one, but requests `DXGI_FORMAT_R16G16B16A16_FLOAT` and explicitly sets `DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709` after checking `DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT`. No new postprocess pass, no per-frame conversion on the CPU, no shader compilation while presenting, no mandatory third-party dependencies. The single-pass SDR path does not allocate any additional textures or query HDR state. FP16 doubles the swapchain bytes/pixel; DWM's actual HDR composition cost must be measured.

Selected display detection uses `IDXGIOutput6::GetDesc1`, matched by GDI display name across DXGI adapters. HDR starts only when the output advertises PQ/BT.2020 active colour space. The HDR-only probe checks the state at 2 s intervals while awake/unlocked, refreshing the factory if stale; a detected loss of HDR stops the wallpaper with diagnostics. The existing display/topology-change exit policy remains. Restart ShaderWall after changing HDR or display topology. The probe is not a guarantee that every driver reports mode changes immediately. Preview placement now follows the selected monitor.

Benchmark JSON reports `output_color_space` and `swapchain_format`. The HDR solid baseline is the original dark solid decoded to linear at 80-nit reference white; do not directly compare SDR and HDR solid appearance unless actual SDR white is known. NVML board measurements exclude display electrical power and DWM cannot be isolated by draw timestamps. Compare identical Windows HDR settings, scale, FPS and shaders; record composition/board cost, not just GPU draw time.

## Validation and Codex handoff

Portable results (Linux): compiler orchestration 18/18; package importer 15/15; new HDR tests 6/6; existing pacing 5/5 and metrics 18/18; package truncation, feedback scheduling and HDR package/mode tests pass with ASan/UBSan; both SDR/HDR report metadata and CSV/JSON/per-pass consistency pass. Portable compiler stages use mock output. The FP16 expected bit patterns were checked independently using Python struct half encoding. No Windows SDK, real GLSL compiler chain, D3D11 or DWM execution available here.

1. Finish 0.4 validation first, preserve its source and binary. This branch has not inherited any as-yet-unreported 0.4 fixes. Merge such fixes narrowly; no other architectural changes.
2. Build at `/W4`. Run `validate_glsl.cmd` and `validate_graph.cmd` unchanged to guard SDR behavior.
3. With Windows HDR already enabled by the user, run `validate_hdr.cmd`. It compiles real HDR GLSL and a small feedback graph, then runs a WARP offscreen readback: native SDR clamp control, native HDR, translated HDR, two HDR feedback frames (160 exact FP16 channel comparisons). Checks negative values, 2.5, 12.5, coordinates, and forced opaque alpha. It separately tests hardware FP16 composition swapchain creation, colour-space acceptance and latency handle without creating an HWND. **Neither test establishes physical HDR output.** If actual colour-space support or swapchain setup fails, report the HRESULT rather than silently falling back to SDR.
4. Run `ShaderWall.exe --hdr-info --monitor N` and record selected display and active colour space. Test package mode mismatch, corrupt reload and offline DXBC/SWPH without tool dependencies using non-disruptive/offscreen checks where possible.
5. Only with explicit user permission: a bounded HDR wallpaper run, confirming the visible output and desktop interactions. Test HDR off/on manually with the user controlling the switch. Do not change settings, launch topmost windows, manipulate foreground, lock the session or capture the desktop. A meter or independent user observation is needed to establish actual HDR highlight output. Do not claim that a successful FP16 readback proves DWM's final output is correct.
6. With permission and a quiet desktop, benchmark native SDR and HDR (both with Windows HDR enabled), and HDR HLSL/GLSL at matched resolution and FPS. Record all measurements and note noisy board-power results as inconclusive. Confirm no regression in pacing and no extra render pass.

References: Microsoft [Use DirectX with Advanced Color](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range), [DXGI color spaces](https://learn.microsoft.com/en-us/windows/win32/api/dxgicommon/ne-dxgicommon-dxgi_color_space_type), [CheckColorSpaceSupport](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiswapchain3-checkcolorspacesupport).

# Quiet wallpaper collection

Four standalone native HLSL `mainImage` wallpapers. All use linear Rec.709 SDR, the existing shader parameter/preset ABI and host-owned presentation. No new textures, passes, third-party runtime dependencies or renderer changes. The library offers the bundled shaders once under existing seeding rules.

| Shader | Presets | Implementation |
|---|---|---|
| Paper | Ivory, Graphite, Sage | Time-independent subtle anisotropic value-noise fibres, footprint attenuation, broad lighting and pulp variation. |
| Ambient | Lagoon, Ember, Lilac | Three moving Gaussian-like light fields, quiet left edge; no noise or loops. |
| Starfield | Deep blue, Warm dust, Monochrome | Two drifting hash-lattice layers, footprint-broadened Gaussian stars with amplitude correction, low-contrast dust band. |
| Sky | Sunset, Daylight, Night | FAST analytic scattering with a stylized solar arc, solar disk, separate night sky and optional procedural stars. |

Paper has no time or cursor dependency and is expected to classify static via the existing reflection rules (verify on Windows). The other three have a time dependency even if speed is zero or `animate` false, so do not assume render-once optimization for those cases. All four are intended as visually quiet options; actual GPU costs remain unmeasured.

## Sky cycle

`phase` is a normalized day fraction (0 midnight, 0.25 dawn, 0.5 noon, 0.75 sunset); `period` controls elapsed minutes per cycle, from 1 to 120. Sunset starts slightly before sunset and advances by default; Daylight and Night presets freeze their chosen phase. `animate=false` holds the selected phase regardless of elapsed shader time. Night stars can be disabled. This is an artistic, repeating cycle, not an astronomical ephemeris or local-time synchronization; it does not read the system clock. Changing the period changes phase relative to elapsed time and may jump. Pause/restart semantics follow existing shader time.

Atmosphere implementation adapted from the existing Cirrus adaptation of TheNuclearWolf's FAST (https://www.shadertoy.com/view/7XGGDG), originally supplied as FAST_Skybox.shader with MIT permission. Fitted constants preserved. The shader fades out the twilight model into a separate dark sky rather than extrapolate the fit into deep night. `prepareSun` is still evaluated in the fragment shader; no new CPU uniform evaluation mechanism. The solar arc, exposure and night stars are artistic choices.

## Verification

Reference execution: Linux Mesa llvmpipe OpenGL 4.5, mechanical HLSL subset translation and packed GLSL uniform inputs. Twelve preset renders; 528 Cartesian endpoint/enum/bool renders at 320x180, 480x144 and 180x320; finite normalized RGB and alpha=1. Paper identical at t=0 and t=120. Ambient/Starfield zero speed and Sky animate=false identical at t=0 and t=120. 48 cycle phases sampled, exact equality at phase 0 after one 60-second cycle. Results and actual renders are in bundle validation/. This is not FXC or D3D11 validation.

On Windows: build, compile all four through native wrapper, render all presets, confirm Paper static classification and parameter edit rearming, other shaders dynamic and animation controls functional, check seed/install behavior. Run verify --quick and --full as required by AGENTS.md. Profile on hardware, especially Sky (uniform-dependent atmosphere calculations still execute per fragment).

## Refinement

All declarations, defaults and presets are byte-for-byte preserved. Paper adds a third fine fibre band and a third pulp band, all footprint attenuated. Ambient keeps three light lobes, adjusts their coordinate frame for aspect ratio and compresses overlaps slightly. Starfield adds a meandering dust lane, varied star size and luminance, and blends unresolved cells into an approximate ensemble mean. Sky keeps the FAST fit unchanged, adjusts daylight exposure and composites an artistically tinted solar disk before the radiance rolloff; a faint night band remains periodic.

The updated reference suite repeats all 12 presets, 528 boundary renders, 4 stationary equality checks and 48 cycle samples. `validation/refinement_checks.py` additionally compares exact prior sources, samples star-only energy at six resolutions (1280x720 down to 32x18), and samples 282 twilight phases with stars disabled. The new starfield is intentionally dimmer overall, but its average added linear RGB is more consistent across tested resolutions. The ensemble mean is approximate, not an exact pixel integral. These are reference rendering results, not native GPU timings. No color-pipeline or renderer change. The installer accepts fresh files or the exact previous batch's LF-normalized SHA-256 hashes, never overwrites other edits or user-library payloads.

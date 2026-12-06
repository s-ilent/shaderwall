# Geometric wallpaper collection — revision 3

Four native single-pass HLSL `mainImage` wallpapers. Linear Rec.709 SDR; no assets, cursor inputs, feedback, extra render targets or dependencies. All five parameter declarations and all three presets for each shader are unchanged from revision 1. Every speed range includes zero, which freezes motion but does not change shader reflection or guarantee render-once scheduling.

| Wallpaper | Refined presentation | Presets |
| --- | --- | --- |
| Prism | Transparent equilateral triangular prism with oblique projection. Two Snell refractions trace the red and violet boundary rays from the same entrance point; the visible continuous rainbow interpolates between these rays. Dispersion is exaggerated for legibility; this is an optical illustration, not spectral light transport. | Spectral, Glacier, Copper |
| Vector | Layered horizon silhouettes, brighter striped sun, major/minor perspective grid. Periodic stripe integration approximates area coverage over a local derivative footprint; unresolved lines fade into fog. | Midnight, Ember, Blueprint |
| Modular | Connected quarter-circle tracks, 2x2 block colour groups, whole tiles with a bounded aspect-adaptive frame. Track width breathes globally so shared edge midpoints remain connected. | Bauhaus, Marine, Mineral |
| Interference | Four harmonics reconstructed with separable sinc filtering of local phase derivatives; broader colour transitions and a narrow illuminated core. | Opal, Cobalt, Rose |

The host colour pipeline and ABI are unchanged. Prism replaces view-ray clipping with analytic projected edges and a small number of traced light rays. Interference uses more trigonometric functions. No hardware timing or performance improvement is claimed. The ordinary renderer resolution scale controls fragment cost.

## Reference checks

`validation/render_geometric.py` is a Mesa EGL reference test with a mechanical HLSL-to-GLSL subset translation. It checks all twelve presets, all combinations of numeric parameter endpoints across three aspect ratios and three palettes (576 total), time-dependent motion and exact zero-speed invariance. `validation/check_prism.py` checks the actual Snell geometry using independent scalar math and creates an equal-settings before/after comparison. Vector, Modular and Interference are unchanged from revision 2; their previous filtering checks remain applicable. These checks do not exercise native FXC, D3D11, Windows presentation or real GPU timing. Run the repo verification gates before integrating.

Existing imported payloads are immutable. Reimport to get the revised artwork. Seed titles and file paths are unchanged.

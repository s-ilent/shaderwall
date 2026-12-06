# Culture

A living, procedural wallpaper based on the Gray–Scott reaction-diffusion equations. The only source of truth is `shaders/culture.json`: a Common snippet, a self-feedback Buffer A and an Image pass. Import the JSON through ShaderWall Settings' wallpaper library (with import tools installed) or use `python tools/pack_wallpaper.py shaders/culture.json -o culture.swp`. Requires the SWP8 graph input integration. The desktop runner and screensaver consume the resulting self-contained package without Python or the original JSON. This source is offered in the import-tools distribution, not automatically seeded as a compiled wallpaper in runtime-only distributions.

Buffer A holds two chemical concentrations in RG16F (4 bytes/texel); two ping-pong textures, no mipmaps, no external assets. A nine-point Laplacian and one explicit Gray–Scott update per rendered frame are used. The revised display pass reconstructs the concentration field with four bilinear taps of a cubic B-spline, then draws antialiased isolines, matte colour fields and a broad compositional gradient. No per-colony lighting or specular term. Input and output coordinates retain the graph's existing orientation conventions. Image is authored in linear Rec.709 SDR; presentation is host-owned. The feedback buffer runs at 25% of Image dimensions (1/16 as many texels). The renderer's own output surface and resource overhead are additional to these estimates.

| Display | Render scale | Feedback size | Two RG16F surfaces |
|---|---:|---:|---:|
| 1920 × 1080 | 0.5 | 240 × 135 | 259,200 B (0.247 MiB) |
| 3840 × 2160 | 0.5 | 480 × 270 | 1,036,800 B (0.989 MiB) |
| 3840 × 2160 | 1.0 | 960 × 540 | 4,147,200 B (3.955 MiB) |

## Controls

Verdigris (default), Amber, Porcelain and Amethyst set both chemistry and colour. Feed and Decay control chemical behaviour; other combinations can produce sparse, uniform or extinguished colonies. Simulation speed controls the integration step, bounded to 0.25–1. It is frame-based: 30 FPS gives 30 integration steps per second at speed 1; lower frame rates evolve more slowly. No catch-up or unbounded time steps. Line detail (the original `relief` key), palette and brightness affect only Image; live edits to chemistry affect subsequent updates without clearing state. The initial seed is deterministic, with closer spacing for small preview buffers; occasional new colonies can be disabled. The cursor is opt-in; hold the left button over the wallpaper to seed locally. Hover without pressing leaves chemistry alone. Preview interaction follows existing ShaderWall permission policy; the saver never receives live cursor data. Resize or reload may reset state under the existing graph lifecycle. Live changes to the shader's params do not request a graph resize.

## Verification

`validate_graph.cmd` additionally packages Culture and runs the offscreen WARP test. The native test covers deterministic independent graph instances, feedback evolution, palette-only edits (recolour then restore without changing history), button-up neutrality and a local brush. It does not benchmark GPU performance. The product compiler and WARP test need to run on Windows.

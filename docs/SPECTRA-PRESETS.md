# SPECTRA configurable wallpapers

Six native HLSL ports of the user-owned SPECTRA optical demo: Oil Slick, Newton, Fire, Plasma, Biolume and Ferro. The models remain separate so the compiler can eliminate irrelevant optical kernels. The four original caustics remain available unchanged.

Each has eight declared parameters. Defaults are the original Subtle preset; no textures, feedback, added render passes or display colour changes are required. These remain SDR-authored shaders with their existing filmic look, displayed by ShaderWall's established pipeline. Change desktop **Cursor interaction** separately to allow input. The strength control applies only when the input is valid. Holding the left button strengthens the instantaneous local wave; there is no stored ripple history.

| Preset | Exposure | Dispersion | Pattern scale | Flow speed |
|---|---:|---:|---:|---:|
| Subtle (default) | 0.72 | 0.011 | 4.8 | 0.36 |
| Quartz | 0.80 | 0.004 | 6.8 | 0.28 |
| Prism | 0.88 | 0.025 | 4.2 | 0.42 |
| Abyss | 0.48 | 0.007 | 6.2 | 0.22 |

These values are taken from `spectra.html`. Enter them in the generated controls or in the assignment's `parameters` table. The renderer does not yet implement named metadata presets or preset buttons. Example Quartz override:

```toml
parameters = { exposure = 0.80, dispersion = 0.004, scale = 6.8, flow = 0.28 }
```

Film indices: 0 model default (Oil Slick selects oil, Newton selects dichroic, other models use pure); 1 Oil; 2 Soap; 3 Dichroic. Medium indices: 0 Auto; 1 Ember; 2 Biolume; 3 Plasma; 4 Aurora; 5 Solar; 6 Chrome; 7 Optics. Preserve enum ordering for existing saved configurations. Spectral samples: 6 Eco, 9 Balanced, 12 High, matching the source's sample counts. ShaderWall's existing render-scale setting replaces the browser's backing-buffer quality factor. More samples increase work; actual GPU cost has not been measured. Flow multiplies elapsed time, so changing it may rephase the animation even though the renderer itself is not restarted.

The existing library stores imported copies; updating bundled files does not replace a user's imported shader. Reimport the new HLSL to access the declarations. Do not rewrite private library contents or migrate settings automatically.

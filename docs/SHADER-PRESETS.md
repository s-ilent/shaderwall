# Shader-authored presets (native HLSL)

Use `// @shaderwall preset "Name" key value ...` after all `param` declarations, before code. Example:

```hlsl
// @shaderwall param float speed 0.11 0.02 0.6 "Animation speed"
// @shaderwall param color tint 1 1 1 "Colour tint"
// @shaderwall preset "Original"
// @shaderwall preset "Glacier" speed 0.08 tint 0.55 0.85 1
```

Keys must be declared, unique within each preset, and type/range-correct. Floats and integers use existing decimal syntax; booleans are `true`/`false`; enums use zero-based integer indices; colours use three sRGB components (same convention as `param color`). Labels are quoted UTF-8; escaped quotes/backslashes are supported. Up to 16 presets, with the existing 4096-byte metadata bound shared across parameters, presets and cursor. Duplicate names, forward parameter declarations and invalid values reject the source. No arbitrary text substitution, additional bindings, package changes, or new dependencies.

Selecting a preset **replaces** the override set with its values relative to authored defaults; unspecified parameters revert to defaults, not previous settings. Values equal to defaults are omitted. Presets never change the schema, shader code, animation clock or cursor permission. The editor generates wrapping buttons and indicates matching values. Manual edits leave the preset selected only while values match; equivalent presets may both match. The saved assignment stores typed values, not the preset name. This makes saved values independent of renaming or removing a preset. Reset restores authored defaults. Existing parameter profile/preview/live-update mechanisms are reused.

Bundled optical shaders get Subtle, Quartz, Prism and Abyss. Silk, Contour, Mercury and Phosphor get Original plus three distinct presets. Brightness and shape controls are artist-selected; defaults retain the existing algorithms and colour modes. The first three use a linear tint filter. Phosphor's white tint retains the original coloured traces; other tints recolour their luminance. Preview colours remain SDR-mapped by the existing host. These controls do not imply reduced GPU workload or render-once behavior at slow speeds.

GLSL/SWP metadata is not implemented by this extension. See handoff for next compatibility work.

# Static shader scheduling

A shader that provably does not change over time is drawn once after a successful load, and its composition surface is retained. Further scheduling passes do not issue draws or Presents for that output. Host validation, reload polling, input handling and recovery keep their normal low-frequency cadence. This is not a claim of zero DWM or GPU power.

## Classification

Classification uses D3D11 reflection of the compiled pixel shader, not source names.

| Condition | Classification |
|---|---|
| All used `b0` fields lie within resolution xyz (bytes 0–11) | Immutable. |
| Graph channel-resolution fields (`b2` bytes 16–79) | Immutable. |
| A graph-owned static texture binding | Immutable. |
| Time, delta, frame, date, channel time, unknown resource, invalid or missing reflection, ambiguous variable range | Dynamic. |
| Graph pass reads a previous-frame buffer | The graph is dynamic. |

A graph is static only when every pass qualifies and no channel reads feedback. Unused declarations do not imply animated work; packed variables may be classified dynamic even when only some components are read. The classification is conservative by design.

New GLSL wrappers expose resolution xyz and time as separate reflected members without changing offsets (0 and 12). Old GLSL, DXBC and SWP assets must be recompiled to benefit, because a packed resolution/time variable is treated as dynamic. The binary format and constant-buffer sizes are unchanged.

## Behaviour

- A successful reload or renderer recreation re-arms presentation once. A failed reload keeps the previous classification and image.
- Occlusion and manual pause do not discard the retained surface.
- An already-presented static output is not made ready or waited on.
- Benchmarks bypass render-once so that historical draw and cadence comparisons remain valid. `--stats` reflects normal live behaviour.
- `--continuous` on the single-output or `--multi` command line restores continuous drawing for the session. It is not stored in a profile.
- The screensaver honours static scheduling. A bright static screensaver is not recommended for OLED panels.

## Validation

`validate_static.cmd` compiles a static gradient, a time-dependent gradient, the ABI test shader and a feedback graph fixture, then runs the reflection test over the resulting DXBC and SWP inputs. It attaches to no desktop and presents nothing.

Supervised checks: retain and resume across reload, invalid reload and manual pause; `--continuous` comparison on the same shader; screensaver behaviour on a static shader.

## References

- [src/static_policy.h](../src/static_policy.h)
- [src/static_reflection.h](../src/static_reflection.h)
- [src/renderer.h](../src/renderer.h)
- [validate_static.cmd](../validate_static.cmd)
- [docs/SCREENSAVER.md](SCREENSAVER.md)

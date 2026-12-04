# Static shader scheduling (0.8.0 RC1)

Normal single-monitor, multi-monitor and screensaver loops render a provably static shader once after a successful load, then retain its composition surface without issuing more shader draws or Presents. Host validation, reload polling, input handling and recovery still run at their existing low-frequency cadence. This is not a claim of zero DWM or GPU power.

Classification uses D3D11 reflection of the actual compiled pixel shader, not source-name heuristics. Used b0 fields contained entirely in resolution xyz (bytes 0–11) are immutable. Graph channel-resolution fields (b2 bytes 16–79) and graph-owned static texture bindings are immutable. Time, delta, frame, date, channel time, unknown resources, invalid/missing reflection or ambiguous variable ranges stay continuous. A graph is static only if every pass qualifies and no channel reads a previous-frame buffer. Existing feedback execution is unchanged. Reflected flags are conservative; unused declarations do not necessarily imply animated work, and packed variables may be classified dynamic even if only some components are read.

New GLSL wrappers expose resolution xyz and time as separate reflected members without changing offsets (0 and 12). Recompile old GLSL/DXBC/SWP assets to benefit: old packed resolution/time variables are conservatively dynamic. The binary format and constant-buffer sizes remain unchanged. Actual compiler layout and readback are Windows validation gates.

Successful reload or renderer recreation re-arms presentation; failed reload retains the previous classification and image. Occlusion/manual pause does not discard the composition surface. No readiness wait is installed for an already-presented static output. Benchmarks deliberately bypass render-once to preserve historical draw/cadence comparisons; --stats reflects normal live behavior. Use --continuous on the single-output or --multi command line for a session-only comparison/escape hatch (not stored in a profile). Screensaver mode honors static scheduling but a static bright screensaver is not recommended for OLED. No change to Windows display standby.

Example (run manually, not in unattended tests):

```
ShaderWall.exe --no-config --shader shaders\static-gradient.hlsl --stats --seconds 15
ShaderWall.exe --no-config --shader shaders\static-gradient.hlsl --continuous --stats --seconds 15
ShaderWall.exe --multi --no-config --all --shader shaders\static-gradient.glsl --seconds 15
```

Expected first run: one initial present after eligibility, then zero; second run: continuous at configured FPS. For the dual run, each available output presents once. Test static-to-dynamic, dynamic-to-static, static-to-static and failed reload; test mixed static/dynamic outputs and supervised recovery. No desktop capture or foreground manipulation. `validate_static.cmd` exercises portable policy and actual FXC/GLSL reflection, including feedback; run all existing ABI, HDR, graph and multi validators to establish ABI parity. Actual Win32 rendering and compositor retention still need validation.

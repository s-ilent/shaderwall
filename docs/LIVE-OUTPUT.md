# Live output changes and shared resources

A running multi-output engine accepts a compatible profile save and applies output changes without restarting the process. Compiled shaders and packaged assets are shared between outputs through immutable GPU caches. Adaptive resolution bounds render scale to the configured GPU budget; see [performance](PERFORMANCE.md).

## Live output reconfiguration

The editor's save notifies the engine, which reloads the profile and checks compatibility. Path, HDR mode and render scale are queued as one request per output.

| Change | Behaviour |
|---|---|
| Shader path | Prepared before publication. A failed load keeps the previous shader, animation and feedback state. |
| Render scale only | Preserves the single-pass shader and the animation clock. Static shaders are re-armed once. |
| HDR mode | Requires Windows HDR already active on that monitor. Changes reset animation. |
| Explicit graph resize | Reconstructs graph resources except shared shaders and assets, and resets simulation state. Arbitrary feedback is not resampled. |
| Raw DXBC with a live HDR transition | Rejected; DXBC carries no mode metadata. Tagged SWP must match the requested mode. |

For a surface change, shader preparation, graph construction, timing allocation and creation of the replacement composition swapchain, view and latency handle complete before the new content and transform are published in one `Commit`. A failure before the commit leaves the current output untouched. A failure after a visual update restores the previous content and transform; if restoration also fails, the output enters the attachment recovery path instead of claiming a rollback. A transient blank frame is possible; this is not seamless presentation.

Old and new surfaces may coexist briefly, and graph reconfiguration may hold old and new graph allocations at once. The existing 512 MiB per-graph budget applies to each graph, not to their sum.

The host window, composition device, visual, shared D3D11 device and context, and ordinary per-output constants are not replaced. Only the affected output's swapchain changes. A queued profile may also be applied during reattachment, including recovery to SDR after HDR loss. A failed request retains the previous active settings and known-good shader; the saved profile is not reverted, so retry with a new save.

Live changes are limited to topology-compatible profiles. Adding or removing a physical override, section names, the shared adapter budget and global workload policy remain structural and require a restart. Single-output CLI mode, fixed benchmarks, preview and the screensaver do not accept live profile control.

## Shared immutable GPU resources

Each adapter keeps two device-local weak caches: exact DXBC pixel shader bytecode, and encoded SWP image and cubemap assets.

- Asset keys include kind, flags (flip and sRGB), mip requirement, face count, lengths and ordered face bytes. Paths and timestamps are not used for aliasing.
- A hit reuses the GPU shader or shader resource view. CPU reflection and HLSL compilation are still performed where the caller needs them.
- Asset upload and mip generation occur only on a miss.
- Only graph code and immutable assets are shared. Per-output constant buffers, graph buffers and feedback, timing, swapchains and render targets stay private.
- There is no per-frame cache lookup. Each map is limited to 256 entries and 32 MiB of key bytes (64 MiB maximum per adapter). Oversized assets bypass the cache. The weak ownership does not retain resources after the last lease is released.
- Graph memory accounting remains conservative on hits.

Actual VRAM savings and CPU cost of the caches have not been measured.

## Validation

`validate_multi.cmd` runs the profile and resolution policy tests, including exact-key cache reuse, eviction, limits and load failures, plus a native hidden test for composition surface changes, shader reuse, invalid-shader rollback, HDR/SDR formats and independent output identity. The graph validator checks a cache hit and confirms that no feedback state is shared between outputs.

Supervised checks with permission: live shader, scale and HDR changes on one output while another keeps running; Windows HDR already enabled; static, animated and multipass shaders; a bad shader and an incompatible SWP or DXBC; repeated scale changes; per-output cadence and recovery. Measure VRAM for two identical SWP packages against two distinct ones before claiming savings.

## References

- [src/multi_controller.h](../src/multi_controller.h)
- [src/editor_model.h](../src/editor_model.h)
- [src/renderer.h](../src/renderer.h)
- [src/immutable_cache.h](../src/immutable_cache.h)
- [src/resolution_policy.h](../src/resolution_policy.h)
- [validate_multi.cmd](../validate_multi.cmd)
- [docs/PERFORMANCE.md](PERFORMANCE.md)
- [docs/SETTINGS-EDITOR.md](SETTINGS-EDITOR.md)

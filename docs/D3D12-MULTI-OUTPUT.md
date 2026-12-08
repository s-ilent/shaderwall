# D3D12 stage 5: shared adapter ownership and multi-output integration

Apply after the stage 1–4 candidates and reconcile with Codex's native fixes.
The remote `renderer/d3d12` branch was visible during preparation (4 commits ahead
of c77f62f4, foundation files and foundation validator, not yet stages 2–4).
This is a patch candidate, not a native-tested commit. Preserve the existing
D3D11 production target; do not merge or change autostart.

## Ownership and scheduling

- `AdapterGpu` owns one D3D12 device, direct queue, global monotonic fence,
  native root signatures, vertex shader, native PSO cache, LUT cache and
  graph root/PSO/immutable asset/mipmap resources. `AdapterPool` weakly maps
  the DXGI LUID to the current healthy generation. It does not pin idle GPUs.
- `SingleRenderer` is now also the output-local renderer used by the existing
  multi-output controller under `SW_D3D12_EXPERIMENT`. It owns one swapchain,
  visual, two allocator/list slots, constant upload region, per-output timing
  ring, parameters, cursor, exposure, feedback buffers and cadence latch.
- Keep original multi controller deadlines, global/monitor pause policies,
  per-adapter budget, live IPC and desktop recovery. When a due output has
  consumed DXGI readiness but its selected allocator is busy, add its fence
  event instead of its DXGI handle to the existing message-aware wait. Do
  not wait inside its per-output loop. One handle per output at most.
- Fence retirement is per output; the shared queue is ordered, not parallel.
  Present and explicit reconfiguration/teardown may still block. For surface
  replacement, prepare the new chain, transform, image PSO and optionally new
  graph before publication. Signal/drain before swapping visual content;
  restore content and transform on failure. A failed restoration raises
  CompositionLost. Graph resize requires its source; pure presentation format
  changes preserve existing feedback history.
- Frame leases also retain the timestamp ring: disabling diagnostics or the
  adaptive budget cannot destroy an in-flight query heap/readback buffer.
  Shader switches that reset the frame ID renew the timing ring to avoid old
  samples being attributed to a new graph. Collect leases even when paused.
- A shared queue submission failure poisons its adapter generation; no other
  output should record into it. Existing recovery detaches affected outputs
  and a new healthy generation is acquired. Real device-removal and failed
  signal paths still need native fault tests. If a signal fails without actual
  device removal and all subsequent drain attempts fail, teardown guarantees
  are not established; treat that as a blocking native validation issue.

## Shared assets

Exact encoded bytes, flags, kind and mip requirement identify an immutable
asset using the existing D3D11 asset key. Decode/upload/generate mips only on
first queue submission. Mark it published after the fence signal succeeds;
other outputs may sample it on later lists on the same direct queue without
waiting for CPU completion. Staging is released only on completed upload fence.
Duplicate indices in one package are deduplicated for initialization. Feedback
textures, graph-local frame/time, descriptor tables, parameters and render
outputs are never shared. Per-graph logical budget still counts every declared
asset as before, even when actual allocation is shared.

## Native validation (Codex)

1. Integrate stages 2–4 and run their gates first. Apply stage 5; inspect
   `git apply --check`, format touched files, and run `verify --quick` before
   each commit and `verify --full` before declaring the phase complete.
2. Build with `zig build -Dtarget=x86_64-windows-gnu -Dd3d12-probe=true -Dd3d12-experiment=true --prefix build`.
3. Run `build\validation\d3d12_shared_policy_test.exe`; run the earlier four
   portable tests. Run `d3d12_graph_test.exe --debug` and `--hardware --debug`.
   Original 6-frame D3D11 comparison remains; added interleaved 6+3 frames
   compare 2,304 FP32 components with analytical expected values, verify
   PSO hits (3) and asset hits (3), test a duplicate sRGB mipmapped WIC asset.
   Both graphs submit before waiting on the final fence where possible.
4. With production wallpaper exited, run:

   ```bat
   build\bin\ShaderWallD3D12.exe --all --no-config --shader build\bin\shaders\aurora.hlsl --fps 20 --scale 0.5 --seconds 30 --no-tray --d3d12-debug
   ```

   Confirm one `Shared D3D12 adapter device` message per LUID, one swapchain
   per output, correct cadence/presents, and no error/corruption messages.
   Repeat with a separate temporary multi profile at different per-monitor
   FPS, scale, shader, parameters, SDR/HDR and exposure. Do not register the
   experimental executable as startup owner. If testing IPC or tray, isolate
   from ordinary resident instance and do not write the normal profile.
5. Use a slow graph on one display and a cheap shader on the other. Verify
   the cheap display's scheduler is not blocked waiting for the busy display's
   allocator; capture actual GPU queue delay and Present duration separately.
6. Pause one display, resume, cover/uncover, toggle budgets and diagnostics,
   swap shader and parameters on only one output. Verify independent clocks,
   history and cadence, no extra bakes/uploads, no catch-up, no dangling query
   resources. Check native static wallpaper retained-frame path.
7. Change scale, SDR/HDR and packed HDR; test combined shader+surface changes
   and injected invalid shader; verify transactional rollback. Test unplugging
   and reconnecting one display, Explorer restart, device removal, failed
   submission, and reattachment. Check the other adapter is unaffected when
   available. Use debug/GBV separately from benchmark runs.
8. Report native compile failures, warnings, debug messages, measured rates,
   actual adapter count, memory/CPU and GPU power, and visual HDR results.
   Do not infer native results from portable policy tests.

## Executed locally

GCC C++17 `-Wall -Wextra -Werror -pedantic -fsanitize=address,undefined`
with frame pointers and non-PIE: container classification, native layout,
frame leases, graph layout (30,809 checks), shared policy all passed.
No Windows toolchain in this environment. No native test run, no actual
composition, no physical HDR or comparative performance result. Patch context
checked against existing local stage snapshots and sparse reconstructed
controller/build hunks, not a complete checkout. Native build/gate and debug
layer are required before commit per AGENTS.md. No remote branch edits here.

## Next

Native integration fixes first; then bundled DXC, SM6 capability/reflection
and cache identity. Continue to use the same shader wrappers and benchmark
identical DXBC on D3D11/D3D12 before introducing DXIL as a variable. Editor
and screensaver remain D3D11; no silent switch of production defaults.

# Stage 7A — screensaver and offscreen Settings wallpaper previews

Prepared from stage 6 snapshots, with Codex's 0a66590 report as the native
baseline. Stages 5 and 6 still require semantic integration; do not discard
Codex's native fixes to make this patch apply. Keep production D3D11 unchanged.

## Integration

1. Merge stages 5 and 6, build and validate as agreed. Preserve `Surface::retire`,
   bounded waits, failed allocator latches and debug/GBPV capture.
2. `git apply --check shaderwall-d3d12-stage7.patch`; apply if clean, otherwise
   port the `d3d12_single.h` hunks semantically onto the formatted native tree.
3. From the repository root, generate controller/build integration hunks:

   ```cmd
   python PATH\shaderwall-d3d12-stage7-integrate.py > stage7-consumers.patch
   git apply --check stage7-consumers.patch
   git apply stage7-consumers.patch
   ```

   Use cmd.exe redirection (PowerShell's legacy text redirection can change the
   encoding). The generator is read-only, checks anchors and emits no diff if
   any anchor fails. Review the result; it is not a blind auto-merge. The new
   build flag is `-Dd3d12-consumers=true`. The existing `-Dimgui=true` enables
   the experimental editor, which reuses the existing D3D11 ImGui UI. There is
   no change to the release executable allowlist or registered screensaver.

## Screensaver

`ShaderWallD3D12.scr` uses the same adapter owner as the D3D12 desktop renderer.
It retains `/s`, `/p HWND`, `/c`, the inherited preview-config path, saver
coordination mutex, input exit and display-power behavior. Existing saver
config and shader fallback are preserved. The scheduler consumes DXGI readiness
then waits for the output slot fence (one wait handle per output). No GPU wait
inside the normal output iteration. Child preview resizing continues to rebuild
its renderer. It uses the parent monitor adapter when known. The experimental
editor launches this saver for its full-screen draft preview. The saver opens
the experimental editor for `/c` if present, otherwise ordinary Settings.

## Offscreen rendering and bridge

`SingleRenderer` gains an explicit SDR8 offscreen target, not a hidden swapchain.
It shares its native/graph recorder, root signatures, caches, shader ABI, static
latch, parameters, cursor, LUT and frame leases with the wallpaper path. Target
is RGBA8, resting in COPY_SOURCE; one frame slot transitions to RENDER_TARGET,
records, transitions back and copies to a readback buffer. One outstanding
result maximum; a second submission is rejected until the first is consumed.
Fence completion precedes CPU mapping. No synchronous GPU wait per preview tick.
The readback row pitch and byte range are checked, with tightly packed RGBA
output. A 320x180 preview transfers 230400 bytes each way at up to ~15 Hz
(~3.46 MB/s each direction, logical data only, not measured bus traffic).
The bridge uses a D3D11 default texture and stable SRV for ImGui, not D3D11-on-12
or shared-resource interop. Adapter acquisition is weak and LUID keyed, UI-thread
only; simultaneously alive hover and thumbnail previews can share GPU caches.
Hover workers keep native source compilation off the UI thread. The first image
is not advertised until the readback is finished; pending previews keep their
last completed image. Static shaders update once. Parameter/exposure edits rearm
the latch and preserve graph time. Thumbnail generation submits a single frame,
then polls in subsequent UI ticks and saves the existing RGBA wire format.
Refresh discards outstanding thumbnail jobs; a controlled destructor may drain.

## Deliberately deferred

This is stage 7A, not a complete UI migration. The experimental saver and editor
use FXC/DXBC initially. DXC-specific editor builds and raw DXIL library metadata
support require coordinating the compiler selection for graph/source preparation
and preserving the D3D11 self-test reference. The existing HDR settings UI,
ImGui swapchain, fonts, icons, PNG exports and UI screenshot readback remain
D3D11. Do not call SDR gallery/hover previews physical HDR validation. Native
DX12 ImGui backend, descriptor allocation and HDR preview output are 7B. The
existing config IPC and profile semantics are unchanged. No new resident engine
dependencies. The experimental products are not production release artifacts.

## Validation

Run existing phase 1–6 validators and the new ones:

```cmd
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true -Dd3d12-probe=true -Dd3d12-experiment=true -Dd3d12-consumers=true -Dimgui=true
build\validation\d3d12_preview_policy_test.exe
build\validation\d3d12_preview_test.exe --debug --gpu-validation
build\validation\d3d12_preview_test.exe --hardware --debug --gpu-validation
```

The native preview test checks exact RGBA, first-result publication, independent
preview state, rollback, static latch, exposure, graph output and UI upload
readback. Debug checks inspect messages after both preview objects are destroyed.
Test actual saver `/s` on both monitors, `/p` in Windows Screen Saver Settings
using a preview harness or registered experimental file only with explicit
permission, `/c`, draft-preview IPC, HDR/scRGB/PQ (not merely offscreen), exit on
input, parent-window resize/destruction, display off, and clean teardown.
Do not alter the user's registered saver/autostart without approval. Test editor
hover A -> B, rapid hover cancellation, invalid source, live overrides/exposure,
HDR-authored SDR preview, cursor, static latch, asynchronous thumbnail queue and
folder refresh/delete while a copy is in flight. Re-run existing editor tests,
exports, and D3D11 reference tests. Native GBPV coverage must include teardown.
Measure editor CPU/GPU/memory only with debug disabled. Avoid a silent DXBC
fallback when the DXIL experiment is eventually enabled. Run `verify --quick`
before each commit and `verify --full` before completion.

Executed here: portable preview footprint test (392211 assertions, ASan/UBSan),
Python syntax and integration-anchor fixture checks, core patch apply check
against the stage 6 header snapshot. Windows native build, actual presentation,
GBPV and real editor responsiveness remain untested here. The integrated stage
5/6 sources are not yet present on the branch; semantic reconciliation remains
necessary. No remote commit or merge was made.

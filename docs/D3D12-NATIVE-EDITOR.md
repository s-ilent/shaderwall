# Stage 7B — native ImGui D3D12 editor

Implementation candidate, not a Windows-validated build. Latest observed native
branch head: 0a66590e12d1943f4bd5eb1643352a2133b48b7b. This patch depends on the
semantic integration of stages 5, 6 and 7A. Preserve Codex's native fixes,
particularly bounded waits, failed-signal handling, Surface::retire and debug
capture. The full repository is not mounted here. No commit or merge to main.

## Integration

Apply core `shaderwall-d3d12-stage7b.patch` after stage 7A. Reconcile formatting
and native interface changes semantically, not by reverting earlier fixes.
`d3d12_single.h` adds an optional sampled offscreen mode at the end of its
constructor. `dxc_runtime.h` serializes calls on the shared runtime because the
editor compiles source on a worker. Both edits are relative to previous patches.

Then generate the controller/build diff from the worktree, using cmd.exe:

```cmd
python PATH\shaderwall-d3d12-stage7b-integrate.py > stage7b-ui.patch
 git apply --check stage7b-ui.patch
 git apply stage7b-ui.patch
```

The generator does not edit files; it validates exact anchors and emits nothing
if a transformation fails. It was tested on focused synthetic anchor fixtures,
not the whole native branch. Review the generated diff, particularly conditionals
and any formatting-induced conflicts. Keep the generator outside the product or
move its tests with it if integrating it as a repository tool. The fixture test
accepts the generator path as its first argument.

## Architecture

The native UI uses the unmodified pinned ImGui v1.92.5 DX12 backend. Same HWND,
Win32 event handling, existing editor widgets and configuration IPC. Two UI frame
slots own separate command allocators/lists; ImGui's render-buffer ring is indexed
by actual rendered UI frame, not the swapchain's current index. A skipped
zero-sized draw does not advance the UI/ImGui ring. Reuse waits only when the
slot fence is outstanding. The same AdapterGpu/direct queue is used for the UI,
hover previews and asynchronous thumbnail generation. No D3D11-on-12.

Application texture IDs are GPU SRV handles in a shader-visible heap. 4096 slots
are bounded and generation tagged. UI slots retain application texture owners
and upload staging resources until the associated fence completes. This includes
textures whose cache entries are evicted after ImGui records their IDs. The
font backend allocates/free its dynamic atlas descriptors through its documented
callbacks, under its NumFramesInFlight retirement policy. No ImGui backend
source modifications. Upstream atlas creation/update can synchronously wait;
this is not a promise of completely asynchronous UI rendering.

Live offscreen targets use RGBA8 and end in PIXEL_SHADER_RESOURCE. They allocate
no readback buffer and do not issue a copy. Queue ordering ensures the preview
write precedes UI sampling; later preview writes follow earlier UI reads. One
preview allocator slot is polled, never synchronously waited in ordinary ticks.
The UI frame pins the sampled resource even if the preview model is discarded.
Ordinary preview replacement/destruction can still use the existing conservative
renderer teardown wait; measure UI latency before optimizing this path.

Thumbnails use the capture mode and persist exactly the existing 320x180 packed
RGBA file. UI uploads are recorded before the ImGui draws in the same list;
PNG exports capture only hidden fixture backbuffers and use existing PNG channel
conversion. Resize and shutdown drain the queue, including queued presentation,
before destroying swapchain/ImGui objects. Device-removed and failed-signal
exception cleanup require native validation. No change to production startup,
registration, or persisted settings format. Native editor manual launch selects
the matching engine, and saver settings routes prefer the matching native editor
if present. Existing experimental bridge and D3D11 executables are retained.

## Build and validation

```cmd
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true -Dd3d12-probe=true -Dd3d12-experiment=true -Dd3d12-consumers=true -Dimgui=true -Dd3d12-native-editor=true
build\validation\d3d12_editor_policy_test.exe
build\bin\ShaderWallSettingsNative12.exe --self-test --gpu-validation
build\bin\ShaderWallSettingsNative12.exe --self-test --hardware --gpu-validation
build\bin\ShaderWallSettingsNative12.exe --export-pages build\native-ui-pages --gpu-validation
build\bin\ShaderWallSettings.exe --self-test
build\bin\ShaderWallSettings.exe --self-test-import
```

The native `--self-test` replaces the D3D11-resource-specific fixture with a
native test, then runs the existing UI/layout fixture. It intentionally rejects
`--self-test-import`: run that unchanged on the reference editor. Native checks
cover direct sampling of red/blue, green uploaded thumbnail, invalid replacement,
exposure, graph output, 12 submissions without screenshot synchronization,
resource pinning after owner release, static latch and RGBA capture. Capture all
debug-layer messages including errors at backend teardown. GBV flag enables the
layer before device creation. Debug message check occurs after explicit backend
and swapchain teardown; use external debug capture for any final device release
messages. Run normal visible editor sessions with debug and without debug too.
Test resizing continuously, DPI changes, font atlas edits, hovering, gallery
refresh/eviction, parameter edits, minimizing/restoring, closing while a preview
or thumbnail is outstanding, and the existing configuration IPC.

Provision stage 6's real pinned DXC first, then repeat with `-Ddxc-experiment=true`.
New SM6 outputs are `ShaderWallSettingsNative12DXC.exe` and
`ShaderWallD3D12DXC.scr`; use the matching runtime DLLs. Run native UI tests on both
and the screensaver /s, /p HWND, /c and inherited preview-config matrix. Preserve
DXBC import compatibility, including graphs. The ImGui UI shaders themselves
continue to use the upstream D3DCompile implementation.

Compare exported PNG pages to D3D11 at the same viewport, DPI, theme and scaling;
check content and colour order, not unconditional bit equality across different
UI backends. No visual/physical HDR correctness claim. Gallery previews remain
SDR, including HDR-authored shaders. A separate actual HDR preview window is not
implemented; the audited editor only has the SDR preview path. Raw `.dxil`
library/browse metadata support remains a separate product integration task.

## Checks actually executed in this environment

Eight portable C++17 suites recompiled with clang++ -Wall -Wextra -Werror
-pedantic -fsanitize=address,undefined; all passed: shader_container,
native_layout, frame_leases, graph_layout (30,809), shared_policy, dxc_policy,
preview_policy (392,211), editor_policy (descriptor exhaustion, generation,
stale/double release, handle alignment). Four Python anchor-fixture tests pass,
including generated diff application and fail-closed output. No Windows toolchain
or actual checkout here; no claim of native compilation, validation, UI
performance, or complete semantic integration. Run verify --quick before each
commit and verify --full before completion. Do not merge into main.

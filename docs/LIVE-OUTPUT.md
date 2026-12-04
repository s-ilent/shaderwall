# Live output reconfiguration, immutable resource sharing and adaptive resolution

Renderer-only integration candidate against the distributed 0.16 RC1 tree.
Merge into the current validated tree (dbbb4a5 or later); do not replace the
settings UI, gallery fix, export mechanism, version files or icon assets.

## Live output mode and scale

The multi-output profile notification now permits HDR and scale changes on
existing profiles. It queues path, HDR and scale as a single per-output
request. For a surface change, shader preparation, graph construction, timing
allocation and creation of a new composition swapchain/RTV/latency handle occur
before publishing the new visual content and transform in one DComp Commit.
On failure before commit, the current output is untouched. On visual-update
failure, restore the old content and transform and commit them; if restoration
fails, enter the existing attachment recovery path rather than claim rollback.
No other output's swapchain is replaced. The HWND, composition device, visual,
shared D3D11 device/context and ordinary per-output constants remain intact.
The replacement surface will be drawn at the next eligible frame; there may
be a transient blank frame. This is not a guarantee of seamless presentation.
Old and new surfaces (and, for graph reconfiguration, graph allocations) can
coexist transiently. The existing 512 MiB per-graph budget still applies to each
graph, not to the sum of old plus new graphs.

Scale-only changes preserve the single-pass shader and animation clock/frame.
Static shaders are rearmed exactly once. Explicit graph resizing reconstructs
all graph resources except shared assets/shaders and resets simulation state;
no attempt is made to resample arbitrary feedback. HDR/source changes also
reset animation. HLSL/GLSL source is prepared for the requested mode; tagged
SWP must match. Raw DXBC has no mode metadata and is rejected for a live HDR
transition. Explicit HDR requests require Windows HDR already enabled on that
monitor; this code never toggles Windows HDR. A queued profile can also be
applied during reattachment, including recovery to SDR after HDR loss.
A failed request retains the previous active settings/known-good shader, not
necessarily the previous visible frame if already detached. Saved profile is
not reverted; retry via a new profile notification.

Only existing topology and policy-compatible profiles are live in this patch.
Adding/removing a physical override is still governed by the existing
structural rule; coordinate any live topology work with the new display-tab UI.
Single-output CLI, fixed benchmarks, preview and screensaver do not get live
profile control.

## Shared immutable GPU resources

The existing SharedGpu owns two device-local weak caches: exact DXBC pixel
shader bytecode and encoded SWP image/cubemap assets. Asset keys include kind,
flags (flip/sRGB), mip requirement, face count, lengths and ordered face bytes.
No path or timestamp-based aliasing. A hit reuses the actual GPU shader or SRV;
CPU HLSL compilation/reflection is still performed when needed. Asset upload
and mip generation occur only on a cache miss. Only graph code/immutable assets
are shared; per-output constant buffers, graph buffers/feedback, timing,
swapchains and render targets remain private. Sampler creation is unchanged.
There is no per-frame cache lookup. Each map is limited to 256 entries and
32 MiB of key bytes (64 MiB maximum keys per adapter). Oversized assets bypass
caching; expired keys are pruned on lookup/destruction. Weak ownership does
not retain resources after the last consumer releases its lease. Graph memory
accounting remains conservative even on hits. Actual VRAM savings and CPU
cost require measurements.

## Adaptive resolution (opt-in)

Add `adaptive_resolution=true` to a monitor's multi.ini section or defaults.
Omission/false preserves old behavior. The configured `scale` is the ceiling;
the floor is max(0.1, half configured scale). An existing local GPU budget or
shared adapter budget is required. The policy uses accepted asynchronous GPU
sample IDs and cost at configured FPS, not compositor time, display refresh or
board utilization. Four samples above 115% of budget request a 0.8x linear
scale reduction. Sixty samples below 45% request 1.25x recovery. There is a
five-second cooldown after each successful change. Existing adaptive FPS
remains active (both mechanisms may reduce under load); after resize, retain
the prior FPS cap and let new timing samples recover it. Timing rings and
diagnostic aggregates reset so old-resolution samples cannot drive new decisions.
Only animated single-pass shaders participate initially. SWP graphs (including
feedback) and static shaders are excluded; no forced draw on static/paused
wallpapers. Allocation failure disables automatic resizing until a new shader,
reattachment or settings toggle. Turning off adaptation requests restoration of
configured scale. Effective pixel dimensions and configured scale are in the
existing diagnostic text; structured IPC schema is unchanged.

The editor should expose `Settings::adaptiveResolution` in each display's
performance section, disabled or explained when no GPU budget is configured.
Do not modify the old UI in this renderer patch. The setting parser accepts
legacy profiles; older binaries will not understand the new key on resave.

## Validation

Portable tests: validate_multi.cmd adds resolution_test (434 assertions),
covering bounds, hysteresis, cooldown, failure latch, stale samples, exact-key
cache reuse, eviction, limits, load failure, and profile serialization.
Native multi_win_test adds hidden composition surface changes, shader reuse,
invalid shader rollback, HDR/SDR formats and independent output identity.
Existing graph ABI validator adds cache hit checks and an independent graph
readback after the first graph advances, proving no shared feedback state.
Native Windows execution is pending. No desktop capture, HDR OS changes,
foreground manipulation or actual wallpaper launches are needed for the gate.

Runtime follow-up (user-approved isolated profile): test SDR/HDR mode changes
while Windows HDR is enabled, manual static/animated/multipass resizing, bad
shader and incompatible SWP/DXBC, repeated scale changes, per-monitor frame
cadence and recovery; measure VRAM for two identical SWPs versus distinct assets;
measure expensive and cheap single-pass adaptation, floor fallback and recovery.
Check peak allocation, handle count, GPU timing, presentation interruptions and
no additional rendering during workload suspension. Do not claim hardware
savings or seamless output before these checks.

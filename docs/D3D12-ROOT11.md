# D3D12 optimization 3: Root Signature 1.1 experiment

Baseline: renderer/d3d12 at 9e6addf (direct replay integrated). Keep all changes on that branch. No production selection, shader ABI or bytecode changes.

## Motivation and limits

Root Signature 1.1 lets drivers optimize against binding stability promises. It does not guarantee a performance gain. Microsoft documentation: https://learn.microsoft.com/en-us/windows/win32/direct3d12/root-signature-version-1-1 and https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_descriptor_range_flags .

The experiment converts **only** the single-pass and graph graphics root signatures, preserving all slots, register spaces, descriptor ranges, static samplers, flags and ordering. LUT compute, mip generation, ImGui and probe signatures retain 1.0.

| Binding | 1.1 policy | Rationale |
| --- | --- | --- |
| Root CBVs (native and graph) | DATA_STATIC_WHILE_SET_AT_EXECUTE | The GPU address is fixed in each recorded list; the fence-protected contents can change between executions. Graph pass regions are distinct and populated before submission. |
| Single-pass LUT SRVs | static descriptors, DATA_STATIC_WHILE_SET_AT_EXECUTE | Dedicated LUT heap initialized before recording; first bake is ordered before graphics binding. LUT replacement invalidates replay via the existing key. |
| Graph SRVs (channels and LUT) | DESCRIPTORS_VOLATILE + DATA_VOLATILE | Graph rewrites descriptor slots and feedback textures; intentionally preserve 1.0 semantics for these bindings. |
| Graph sampler table | static descriptors, no data flags | The sampler table is initialized at graph creation and is not rewritten. Sampler descriptors do not carry data flags. |

Do not promote dynamic CBVs to DATA_STATIC: replay may update the upload memory after recording. Do not apply static descriptor flags to the graph SRVs. Verify these promises with GBV, especially if graph replay is added later. The old root/PSO caches are per adapter owner, so the selected mode is fixed per Device wrapper lifetime; no hot mode switching or new cache keys.

`SHADERWALL_D3D12_ROOT11=1` selects the experiment at device construction. Unset or 0 retains 1.0. Query feature support and resolve the versioned serializer from the already-loaded d3d12.dll. Missing support/export falls back explicitly to 1.0; serialization or creation failure on supported hardware is not swallowed. The new helper logs the effective version when creating a requested root. No new mandatory serializer import or Agility SDK requirement.

## Integration

From the branch worktree (cmd.exe redirection, not legacy PowerShell UTF-16):

```
git apply --check PATH\shaderwall-d3d12-root11.patch
git apply PATH\shaderwall-d3d12-root11.patch
python tools\root11_integrate.py > build\root11-integration.patch
git apply --check build\root11-integration.patch
git apply build\root11-integration.patch
python tests\test_root11_integrate.py
```

The generator touches only Device, the two graphics-root creation sites and build.zig. It expects unique exact anchors and emits no partial diff. The anchors were checked against 9e6addf; full integration/native compilation still pending. Preserve replay, dirty uploads and profiling changes. Format using the repository toolchain and verify --quick; verify --full before promotion.

## Native acceptance

Build with existing `-Dd3d12-experiment=true -Ddxc-experiment=true` plus consumers/native-editor flags as appropriate, with DXC provisioned. Run:

```
build\validation\d3d12_root11_policy_test.exe
set SHADERWALL_D3D12_REPLAY=0
build\validation\d3d12_root11_test.exe --gpu-validation
build\validation\d3d12_root11_test.exe --hardware --gpu-validation
build\validation\d3d12_root11_dxc_test.exe --gpu-validation
build\validation\d3d12_root11_dxc_test.exe --hardware --gpu-validation
set SHADERWALL_D3D12_REPLAY=1
build\validation\d3d12_root11_test.exe --gpu-validation
build\validation\d3d12_root11_test.exe --hardware --gpu-validation
build\validation\d3d12_root11_dxc_test.exe --gpu-validation
build\validation\d3d12_root11_dxc_test.exe --hardware --gpu-validation
```

The test creates reference and candidate owners on the same adapter and compares full 64x64 RGBA images across changing time, params, cursor, exposure, reload, LUT bake and two-pass graph. An unsupported 1.1 feature is a skip (exit 77), never a pass. Inspect effective root version logs and GBV startup notice. Both owners' queues are drained and warnings/errors checked after renderer destruction. Test mode is process-local; no persistent environment changes. If dirty upload phase is integrated, repeat with that option enabled.

Additionally rerun the existing replay, graph feedback/mip, LUT, preview, native editor and multi-monitor tests with root11 enabled, including graph descriptor rewrites over both slots, shared LUT first-bake/replacement, desktop SDR/scRGB/PQ, resize, parameter/exposure changes and recovery. Verify actual root version 1.1 on both graphics roots; assert no validation warnings. Existing graph and preview tests are required for the cases not covered by this new small fixture.

## Performance

Do not benchmark with debug/GBV enabled. Use the same build, shader bytecode, target format, resolution, cadence and GPU environment. First compare root11=0/1 with replay off, then with replay on. Keep dirty uploads fixed within each pair. Run Aurora, constant colour, HDR LUT and multipass graph, with counterbalanced order. Record total CPU, ExecuteCommandLists, GPU draw times, presentation times, WS/private memory, VRAM, resident cost and bracketed power. Root 1.1 may improve driver-side binding optimization, may do nothing, or may regress. Do not enable by default on that assumption alone. Unsupported adapters belong to the reference group, not the 1.1 group.

Local checks: 12 portable policy assertions (ASan/UBSan with warnings as errors), 2 generator fixture tests and patch round-trip. No Windows compiler/device available here. No remote commit.

## Measurement record (indicative only)

Replay enabled, per-hit submission in preview at 20 FPS, medians of two
counterbalanced rounds: baseline 80.6 us, Root Signature 1.1 86.5 us,
specialized root 83.1 us, both 85.2 us. No benefit, which is expected: a
replayed list records nothing, so root layout cannot reduce recording work and
the only possible gain would be driver per-execute cost, which did not appear.

Recording path, replay disabled, same conditions: baseline median 187 us,
specialized 171 us, Root Signature 1.1 178 us, both 195 us. The baseline alone
moved from 171 to 202 us between rounds, an 18% spread, so the apparent 5 to 9%
differences are inside the noise floor. These numbers cannot resolve either
stage and must not be used to accept or reject them.

Neither stage is accepted or rejected on this evidence. The deciding run is the
wallpaper-mode matrix on an idle GPU.

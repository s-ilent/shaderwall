# D3D12 optimization 2: dirty-only constant uploads

Candidate based on `renderer/d3d12` at `013a869494b752cbbaee375272905c71b11bd70a`.
No default changes, no shader changes, no new GPU allocations, no root-signature or synchronization changes.
The integration script works with the original recorder and the supplied replay candidate (it replaces the single native write call, wherever the replay integration moved it).
Integrate replay first to avoid invalidating its source anchors. Preserve Codex's profiling changes.

## Design

`NativeUploads` and `GraphUploads` wrap the existing layout writers. Each enabled writer owns a small, ordinary CPU-memory shadow of the last bytes written per fence-protected slot (and per graph pass/block). The shadow is allocated once, not per frame, and only when enabled. It adds about 1 KiB per native renderer and 16 KiB per graph, platform-dependent. No reads from mapped D3D12 UPLOAD memory are permitted. Compare bytes in cached CPU RAM. Compare lengths too; a shortened parameter block clears the old tail, including transitions to no parameters. First use initializes the whole logical extent, including zero padding for graph blocks and the native parameter block. Other native CBV padding is unchanged from the original writer. Do not change `NativeLayout` or `GraphLayout` offsets, constant data types, descriptors or shaders.

An unchanged block issues zero mapped stores. A changed block writes its payload and, when necessary, zeros the now-unused tail. A resource rebind invalidates all shadows, even if a new mapping has the same address. The integrated renderers allocate and map their upload resources once, bind after the initial memset, and keep those allocations across surface reconfiguration; a new renderer/graph gets fresh shadow state. All modifications still happen only after the existing slot fence is complete. The shadow is not a synchronization mechanism. If future code writes the mapping outside these wrappers, invalidate/rebind the shadow before further use. `configure` is a test/control operation before drawing, not an instruction to change an in-flight allocation.

This optimization removes redundant stores, not root bindings. It does not make GPU timestamps faster by assumption. CPU comparisons and shadow copies also cost time. Retain only if measured useful. Graph replay is not part of this change; graph descriptor/command recording is unchanged. No cache of GPU memory contents, generation counters shared across outputs, or changes to GPU lifetime management.

## Integrate

From the isolated branch worktree, after replay and any profiling reconciliation:

```bat
 git apply --check PATH\shaderwall-d3d12-dirty-uploads.patch
 git apply PATH\shaderwall-d3d12-dirty-uploads.patch
 python tools\dirty_upload_integrate.py > build\dirty-upload-integration.patch
 git apply --check build\dirty-upload-integration.patch
 git apply build\dirty-upload-integration.patch
 python tests\test_dirty_upload_integrate.py
```

The generator changes only `src/d3d12_single.h`, `src/d3d12_graph.h`, `build.zig`. It requires exact unique anchors (six graph writes) and emits no partial diff if source has diverged. Do not replace entire headers to resolve conflicts. Use normal `verify --quick`/`--full` gates and format with the repository toolchain. Build with `-Dd3d12-experiment=true -Ddxc-experiment=true` as before.

## Native correctness gates (pending)

```bat
 build\validation\d3d12_dirty_upload_test.exe
 build\validation\d3d12_dirty_native_test.exe --gpu-validation
 build\validation\d3d12_dirty_native_test.exe --hardware --gpu-validation
 build\validation\d3d12_dirty_dxc_test.exe --gpu-validation
 build\validation\d3d12_dirty_dxc_test.exe --hardware --gpu-validation
```

The native test compares whole RGBA images with two renderers sharing the same PSO/device, changing time, parameters, cursor and exposure, resetting/replacing a shader, then rendering a two-pass graph. It checks that stable blocks do not write and that both baseline counters agree. Run with replay disabled then enabled (if integrated). Rerun `d3d12_graph_test` with dirty enabled and disabled, including feedback and mip sampling; rerun replay tests and previews/screensaver/editor validators both settings. Use normal debug/GBV warnings gate including destruction. Desktop check both backbuffers, time/parameter changes and shader replacement (including a smaller parameter schema), HDR luminance change, two outputs with independent data, pause/resume and reconfigure; compare captured pixels and counters. Do not use an unrelated GPU workload as evidence of a performance win.

## A/B measurement

Set only the experimental environment flags in the benchmark shell. Default is OFF. `SHADERWALL_D3D12_DIRTY_UPLOADS=1` enables the optimization; `0` or unset restores reference. `SHADERWALL_D3D12_UPLOAD_STATS=1` prints aggregate counts on destruction; unset for final timing measurement. Stats are cumulative per object, including warmup; not per-phase GPU counters. Counted `store_bytes` is logical bytes passed to memcpy/memset on the mapped allocation, including overlapping baseline zero/copy stores. It does not measure PCIe bytes or hardware traffic, write-combining efficiency, elapsed time or CPU use. Shadow writes are not counted. Report stats on/off in separate runs.

```bat
 set SHADERWALL_D3D12_REPLAY=0
 set SHADERWALL_D3D12_DIRTY_UPLOADS=0
 set SHADERWALL_D3D12_UPLOAD_STATS=1
 rem run identical workload; then repeat with dirty=1
 set SHADERWALL_D3D12_DIRTY_UPLOADS=1
 rem repeat with replay=1 after both isolated experiments
```

Four paired configurations, same binary and shader, alternate order: both disabled; replay only; dirty only; both. Repeat for DXBC and DXIL, Aurora plus a multipass graph. In final clean runs disable stats and debug/GBV; collect CPU profile separately and process CPU/power/working set/VRAM via normal benchmark. Compare medians and ranges across independent rounds; do not equate store counts with a performance gain. Idle GPU requirement and application ownership still apply. Do not close the user's programs without authorization. No production promotion or main merge.

## Local evidence

Portable test (GCC C++17, warnings-as-errors, ASan+UBSan): 50,024 assertions passed. Exact whole-allocation comparisons across 20,000 randomized native updates and 30,000 graph updates, including shrinking/zero parameters, both slots, all graph passes, invalid input, toggling and rebinding. Synthetic 400-frame stream with only frame data changing: 13,440 vs 140,800 logical mapped store bytes, 1,592/2,000 blocks skipped, 90.45% lower counted stores. This is not a hardware benchmark. Python integration fixtures: 3 tests passed. No Windows compiler/GPU available in this environment; native test code, build wiring and application behavior are unvalidated. The generator was tested on focused fixtures, not a complete native checkout.

## Native validation record (integrated)

Integrated at `79185ff` on `renderer/d3d12`, after the replay experiment.
Opt-in through `SHADERWALL_D3D12_DIRTY_UPLOADS=1`, off by default.

Two integration problems had to be fixed. The generator emits CRLF because
Python translates its Windows stdout while the sources are LF, so every hunk
fails context; the patch is normalised to LF before applying, and the command in
the Integrate section above produces the CRLF form on Windows. The generated
`GraphUploads` member also landed in `Graph12`'s private section, blocking the
native validator, so it is now public with no behavioural change.

Ran with the debug layer and GPU-based validation:

| Gate | Result |
| --- | --- |
| d3d12_dirty_upload_test | PASS, 50024 assertions, steady stores 13440 B against a 140800 B baseline |
| d3d12_dirty_native_test, WARP and hardware | PASS, 78 complete image comparisons |
| d3d12_dirty_dxc_test, WARP and hardware | PASS, 78 complete image comparisons |

Fourteen earlier validators pass with the optimization both off and on.

### Structural note for the measurement

A replay hit pays no recording cost at all, so dirty uploads can only affect the
constant-refresh write on the hit path, never the list build. The two
optimizations are largely disjoint and their savings are not additive. Indicative
single runs showed about a 3% submission improvement on the recording path and
no improvement on the replay path, well inside noise. No performance claim is
made and the optimization is not accepted until the A/B run happens with an idle
GPU.

## Removed after measurement

The optimization was removed from the code at the direction that it be retained
only where measurements justify it. The results above are kept as the record.

Submission microseconds per frame, medians, aurora 20 FPS:

| Workload | reference | dirty | result |
| --- | --- | --- | --- |
| preview, single pass | 158.4 | 161.1 | 1.7% slower |
| desktop, single pass | 0.199 ms | 0.158 ms | 20% faster |
| desktop, five-pass graph, DXBC | 0.181 ms | 0.212 ms | 17% slower, GPU also higher |
| desktop, five-pass graph, DXIL | 0.273 ms | 0.247 ms | 10% faster |

Logical stores fell by 92 percent in every case, from 55680 to 4480 bytes on a
600 block workload, so the store reduction was real but did not map to a
consistent time reduction. The five-pass graph, which writes the most constant
data and should favour the approach most, regressed on DXBC and improved on
DXIL, so the effect is not a property of the optimization but of the surrounding
code generation and cache behaviour.

With no consistent benefit, the wrapper, the experiment switch and the build
targets were removed rather than carried as permanent complexity. The constant
writers returned to `NativeLayout::write` and `GraphLayout::write`.

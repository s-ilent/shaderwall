# GPU upload heaps for constant buffers: laboratory result

Status: available, correct, no meaningful benefit for constant buffers. Not
adopted. Recorded here so the question does not need re-opening.

## Availability

`D3D12_FEATURE_DATA_D3D12_OPTIONS16.GPUUploadHeapSupported` reports TRUE on the
RTX 3090 Ti with the installed runtime. `CheckFeatureSupport` succeeds for
`D3D12_FEATURE_D3D12_OPTIONS16` (45). The mingw header used by the Zig build
stops its heap enum at `D3D12_HEAP_TYPE_CUSTOM`, so the laboratory carries the
documented value `D3D12_HEAP_TYPE_GPU_UPLOAD = 5` locally. That is a
laboratory-only definition, not a dependency.

## Method

`--heap normal|gpu-upload` selects the constant buffer heap type. Both run the
same shaders, bytecode, display constants, render target and frame sequence. The
buffer is one allocation with five register blocks per in-flight slot, so a frame
never overwrites constants an earlier in-flight frame still reads. CPU write time
is measured around only the mapped writes, submission time around the execute
call, and GPU time from timestamps. Nothing reads back from mapped memory; the
image hash comes from the render target, not the heap.

## Results

D3D12, FXC, 1920x1080 RGBA8, 60 frames, medians of two rounds.

| Workload | Mode | Heap | Write p50 us | Submit p50 us | Submit p95 us | GPU p50 ms | GPU p95 ms |
| --- | --- | --- | --- | --- | --- | --- | --- |
| cbheavy | unpaced | normal | 0.150 | 28.1 | 68.0 | 0.0348 | 0.0399 |
| cbheavy | unpaced | gpu-upload | 0.100 | 24.5 | 70.3 | 0.0338 | 0.0348 |
| cbheavy | paced | normal | 0.400 | 101.2 | 205.8 | 0.0358 | 0.0660 |
| cbheavy | paced | gpu-upload | 0.400 | 102.5 | 215.5 | 0.0348 | 0.0799 |
| aurora | unpaced | normal | 0.100 | 18.5 | 54.9 | 0.0205 | 0.0297 |
| aurora | unpaced | gpu-upload | 0.100 | 28.1 | 61.4 | 0.0195 | 0.0231 |
| aurora | paced | normal | 0.400 | 95.9 | 138.4 | 0.0220 | 0.0471 |
| aurora | paced | gpu-upload | 0.450 | 97.2 | 142.4 | 0.0205 | 0.0328 |

Image hashes are identical between the two heap types for every workload and
mode, so the change is behaviourally transparent here.

## Conclusion

The CPU write cost is 0.1 to 0.45 us either way and the quantisation of the
timer is most of that, so the heap type does not reduce the write cost at these
sizes. Submission time is unchanged within noise and does not favour either heap
consistently.

GPU execution is consistently about 1 us lower with a GPU upload heap across the
pairs, roughly 3 to 5 percent, and the tails are better in three of four. That is
too small and too indirect to justify adoption here: this workload writes 320
bytes per frame, and GPU upload heaps address the case where the CPU cannot
stream enough data through a host-visible limit.

The feature is worth revisiting for workloads that stream large per-frame data,
where the write volume is the bottleneck. For the constant buffers this renderer
uses, it is not worth the additional constraint that reading back from the
mapped memory must never happen.

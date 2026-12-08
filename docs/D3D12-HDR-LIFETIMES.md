# D3D12 stage 3: authored HDR and frame lifetimes

Applies after the stage 1 and stage 2 patches, originally based on c77f62f4.
Experimental only; no Windows compilation, GPU execution or release gate has
been performed by the author. Integrate on renderer/d3d12 after the prior native
fixes; resolve any interface drift without weakening validation.

## Colour path

`color_lut_source.h` extracts the existing compute source verbatim, with no
change to the D3D11 compiler flags or shader math. `d3d12_lut.h` compiles the
same cs_5_0 shader. The 33^3 RGBA16F texture uses a typed UAV and two SRV slots
(t8/t9); static clamp/linear samplers occupy s8/s9. Both SRVs refer to the same
texture, but a validated shader uses only its declared domain. The shader-visible
heap is immutable and owned by the LUT. The compute root uses b7's eight words
as inline constants, safe for this host-owned fixed-layout shader. Native pixel
shader buffers continue to use root CBVs. The compute dispatch and UAV-to-SRV
transition precede the first draw in the same command list. No extra queue or
CPU wait. The object is marked baked only after queue submission and fence
signal succeed; subsequent readers use the same ordered direct queue.

The existing `lut_bake_target` and `lut_cache_key` define the identity. Neither
exposure nor transport invalidates the LUT if its white/peak/HDR/domain are
unchanged. A different target allocates a new immutable texture. Reverting to
an active/in-flight target may reuse it. The weak cache does not pin unused
textures. Cache ownership is currently renderer-local, with one device per
single-output renderer; it must move to the per-adapter owner for multi-output.
The SDR-only root signature still needs no shader-visible descriptor heap.
No change to authored shader headers or package formats.

## Lifetimes and PSOs

`FrameLeases` holds strong references to PSO, LUT (including descriptor heap)
and baker for each submitted frame. An unsealed lease is retained if submission
fails, and UINT64_MAX from GetCompletedValue does not count as completion.
The controller collects completed leases during frame admission and static/paused
checks. Shader replacement no longer waits for the last fence. The candidate
PSO, LUT and compute pipeline are created before the old shader is replaced.
PSOs are weak-cached by exact pixel bytecode, RTV format and root variant; the
vertex shader is fixed per device. Cache hits are only promised while the
object is still live. Surface replacement and teardown remain conservative
synchronous drains. This is not a general descriptor allocator; one immutable
three-descriptor heap per LUT is a deliberately small single-pass design to
replace with a common graph descriptor layout when needed.

GPU timing retains the stage 2 draw-only scope; the first LUT bake cost appears
in submission/frame cadence and is not included in the timestamp interval.
Measure bake duration separately before comparing cold switching performance.

## Validation

Build with the project Zig and MSVC verification environment:

    zig build -Dtarget=x86_64-windows-gnu -Dd3d12-probe=true -Dd3d12-experiment=true --prefix build
    build\validation\d3d12_frame_leases_test.exe
    build\validation\d3d12_lut_test.exe --debug
    build\validation\d3d12_lut_test.exe --hardware --debug

The native LUT test compares all 143,748 half components for each of six
SDR/HDR/domain combinations against D3D11, reports bit differences and maximum
absolute/relative errors, rejects nonfinite values or nonunit alpha, and
repeats D3D12 readback. Initial comparison tolerance is 2e-6 absolute plus
0.1% relative of the larger magnitude; report actual error before deciding
whether any compiler/driver difference warrants a change. Check that the
D3D12 debug queue is clean. This tests compute and copy, not final pixel
sampling or physical display output.

Supervised checks (exit ordinary ShaderWall first):

    build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\hdr-aurora.hlsl --preview --sdr --fps 20 --seconds 15 --d3d12-debug
    build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\hdr-aurora.hlsl --monitor primary --hdr --fp16-hdr --fps 20 --seconds 30 --stats --d3d12-debug
    build\bin\ShaderWallD3D12.exe --no-config --shader build\bin\shaders\hdr-aurora.hlsl --monitor primary --hdr --packed-hdr --fps 20 --seconds 30 --stats --d3d12-debug

Only run the HDR desktop cases with Windows HDR already enabled. Check actual
transport and fallback, visual output against D3D11, rapid file reloads between
SDR and authored HDR (including invalid candidates), static pause and resumed
rendering, and resource release. Compare the same compiler, GPU, display,
resolution and frame rate. Confirm no debug errors on repeated reloads and
HDR target changes. Run `verify.cmd --quick` before each commit and relevant
colour/graph/HDR existing validators; full verification before declaring stage
complete. Do not merge into main.

Local checks run: clang++ C++17 with -Wall -Wextra -Werror -pedantic and
ASan/UBSan for frame leases, stage 2 upload layout and stage 1 shader containers.
All three passed. The native validator and renderer remain uncompiled here.

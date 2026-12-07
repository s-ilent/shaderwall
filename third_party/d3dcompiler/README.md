# d3dcompiler_47.dll

Pinned, officially redistributable Direct3D HLSL compiler shipped beside the
ShaderWall executables.

| Field | Value |
|---|---|
| File | `d3dcompiler_47.dll`, x64 |
| Source | Windows SDK `10.0.26100`, `Redist\D3D\x64\` |
| File version | `10.0.26100.7705` |
| Description | "Direct3D HLSL Compiler for Redistribution" |
| Size | 4 741 488 bytes |

## Why it is vendored

ShaderWall targets D3D11 and Shader Model 5, so its HLSL compiler is
`d3dcompiler_47`, not DXC. The renderer, the validation harness and the offline
build tooling all compile through `src/shader_compiler.h`, which loads this copy
in preference to whatever the machine has installed. Shipping it is what removes
the previous `fxc.exe` and Windows SDK requirement from packaged builds and from
shader import.

`LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32` is used for the
pinned copy, so no other directory on `PATH` can substitute a different compiler.
A system copy is the documented fallback for a source build that has not staged a
release.

## Updating

Replace the file from the same `Redist\D3D\x64` directory of a Windows SDK, then
run the full verification gate. Output bytecode is compared against the previous
compiler by the shader output tests; a compiler change that alters pixels is a
regression and must be explained rather than accepted.

Do not substitute `dxcompiler.dll`/`dxil.dll`: DXC is reserved for a future
D3D12 or Vulkan backend and is not used by this renderer.

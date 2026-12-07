# Presentation epilogue specialization: laboratory result

Status: experiment only. Not integrated. The conclusion is that specialisation
is safe and shrinks the pixel shader, but no GPU-time improvement was
demonstrated, so the variant caching and presentation-transition machinery it
would require is not justified on the current evidence.

## What was measured

The laboratory selects the output encoding through a host-owned
`swPresentationEncoding()` helper. The generic body returns
`iDisplay._encoding`; the specialised body returns a compile-time constant.
Everything else is identical: same colour expressions, same exposure gain, same
shader ABI, white and peak luminance and user parameters still runtime values.

Build with `-Dgpu-microbench=true` and run:

```
gpu_microbench.exe --api d3d12 --compiler fxc --workload present \
  --shader build\bin\shaders\aurora.hlsl --encoding 2 --present generic \
  --frames 60 --unpaced --readback --disasm
```

`--encoding` sets the runtime display constant. `--present` chooses generic or
the compile-time constant. `--readback` prints an image hash. `--exposure`
sets the wallpaper exposure gain in EV.

## Bytecode size

| Shader | Compiler | Generic | Specialised at 0 / 2 / 3 |
| --- | --- | --- | --- |
| Aurora | FXC | 5292 | 4380 / 3960 / 4496 |
| Aurora | DXC | 6808 | 6140 / 5828 / 6332 |
| HDR Aurora | FXC | 6996 | 6080 / 5084 / 5620 |
| HDR Aurora | DXC | 8140 | 7556 / 6972 / 7412 |
| Constant | FXC | 2320 | 1408 / 1064 / 1600 |
| Constant | DXC | 4948 | 4144 / 3816 / 4404 |

The epilogue costs 17 to 54 percent of the pixel shader. The relative saving is
largest where the body is smallest, which is the expected shape for a fixed
branch chain amortised over less work.

## Image parity

Eighteen generic against specialised pairs across three shaders, two compilers
and three encodings produced identical image hashes. The exposure sweep at -1, 0
and +1 EV also matched exactly. Encoding does change output, which the constant
shader demonstrates with three distinct hashes across encodings 0, 2 and 3.
Aurora saturates to the same image at these display constants, so it tests
parity but not encoding sensitivity.

## GPU execution time

No measurable improvement. Aurora at encoding 2 measured 0.0328 ms generic
against 0.0266 ms specialised, and HDR Aurora at encoding 3 measured 0.0461 ms
against 0.0379 ms, but encoding 0 was identical at 0.0205 ms both ways and the
direction reverses between runs. That is inside the noise floor of a loaded
machine and no claim is made from it.

The disassembly line counter returned implausible values for small specialised
shaders, so no conclusion rests on instruction counts. Bytecode size is the
trustworthy size measure.

## Relationship to the graph PQ defect

The experiment also exposed a real defect. `swPresentSDRLinearLook` in
`graph_compile.h` reimplemented the linear SDR presentation without the
`_encoding == 3u` case, so an SDR-authored graph on a PQ surface received the
sRGB encode. It is reachable through the bundled `culture.swg` and
`marble.swg`, whose Image passes call it. That is fixed separately by sharing
`swnative::swPresentLinearSDR` between the native and graph wrappers, on branch
`fix/graph-pq-presentation`.

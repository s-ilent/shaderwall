# ShaderWall 0.4 candidate — offline multipass packages

**Status:** source candidate, not yet Windows-validated. Based on the exact 0.3 archive validated by Codex, including the stale snapshot collision fix. The SHA-256 of the imported 0.3 main.cpp is `a72614ad7938fc7c7038e1fc8eca1fcaf1b71a63040cf30bab35d4ce468e2d9c` (also matches the user's final pasted source). See README-0.3.md and README-0.2.md for inherited options and validation history. No Windows runtime/SDK or glslang/SPIRV-Cross/FXC is available in the build environment for this candidate. Do not treat portable tests as real GPU/translation validation.

## Build and use

In an x64 Native Tools Command Prompt: `build.cmd`. Native HLSL, single-pass GLSL/JSON and DXBC retain their 0.3 behavior. No new third-party runtime dependency. The multipass path uses Windows Imaging Component (WIC) for static asset decoding and D3D11 for all rendering; Python and compilers run only during offline packaging. No browser or network access.

Use the existing compiler prerequisites (Python 3.9+, glslangValidator, spirv-cross, Windows SDK FXC; see README-0.3.md for tool overrides). Example:

```bat
python tools\pack_wallpaper.py fixtures\graph.json --assets fixtures\assets.json --scale "Buffer A=0.5" -o graph.swp
ShaderWall.exe --shader graph.swp --fps 20 --scale 0.5
```

`fixtures` contains a diagnostic image, not an attractive wallpaper. For actual wallpapers, export the JSON from Shadertoy and supply local textures. The original JSON importer remains intentionally single-pass; **run pack_wallpaper.py explicitly for multipass or texture-based JSON.** No external tools are necessary to load or reload a completed `.swp`. The packer writes atomically and retains the old file on compilation failure. Re-run the packer after changing sources/assets; ShaderWall watches the package timestamp and attempts a transactional reload, keeping the previous graph if the replacement fails. Successful package reload resets buffer history, graph-local iTime and iFrame. No automatic source/assets watcher or automatic network fetch is included.

```bat
python tools\pack_wallpaper.py my-shader.json --assets my-assets.json -o my-wallpaper.swp
ShaderWall.exe --shader my-wallpaper.swp --stats
ShaderWall.exe --shader my-wallpaper.swp --benchmark --repeat 1 --phase-seconds 12 --warmup 3 --output graph-smoke
```

Asset map: JSON object from exported `src` (or `filepath`, or input ID as string) to local path, or list of six cube-face paths in **+X,-X,+Y,-Y,+Z,-Z** order, all relative to the map file. Absolute paths also work. Example:

```json
{"/media/a/example.png":"assets/example.png", "/media/a/cube.png":["px.png","nx.png","py.png","ny.png","pz.png","nz.png"]}
```

Only local files are read; no asset downloads. Standard WIC-decodable images (PNG/JPEG/BMP recommended) are converted to RGBA8; only first image/frame is used, no animation, ICC conversion or EXIF orientation processing. `vflip=true` reverses file rows before upload; sRGB flag uses the D3D11 sRGB texture format, otherwise samples are linear UNORM values. Cubemap files must have identical square dimensions in D3D face orientation; source-specific face rotations are not inferred. No HDR/volume/static compressed texture formats are explicitly supported. Buffer inputs do not accept explicit vflip/sRGB flags. Input sampler `filter`: nearest, linear, mipmap (trilinear); `wrap`: clamp, repeat. Non-mipmap samplers clamp to LOD0. Mips are generated only if requested by a consumer; the device must advertise autogen support for that format. Explicit shader sampling operations still depend on the compiler/backend.

## Render graph semantics

- Accept one Image, optional Common, any subset of Buffer A–D. Sort execution A, B, C, D, Image, regardless of input JSON order. Resolve links using exported output IDs. Reject missing/duplicate pass/channel/output and unsupported resource types.
- Earlier buffer: current frame. Self/later buffer: previous frame. Clear initial buffers to transparent black, including mips. Float RGBA32F buffer values are unclamped; Image uses the inherited SDR saturation/opaque alpha rule. Per-pass scale relative to internal Image resolution (0.1–1.0; use repeated `--scale "Buffer A=0.5"`). Image scale remains the engine `--scale`. Only allocate the second texture if history is required; only generate mips when requested. No new intermediate allocation for native single-pass input. A package with just Image still uses graph binding code, but no buffer surfaces.
- Buffer texture row 0 is logical GLSL y=0. Buffer wrapper passes physical y directly to mainImage; Image wrapper flips y as 0.3 did. This makes texture/texelFetch coordinates consistent between buffer producers/consumers without per-sample shader rewriting. Direct references to gl_FragCoord and derivative orientation may differ from native OpenGL; not claimed as exact Shadertoy conformance. Cube direction/face selection tested by planned fixture, arbitrary face orientation not yet proven.
- Each pass gets its own iResolution; iChannelResolution actual source dimensions (z=1), unused zeros. iChannelTime corresponds to the sampled buffer surface's graph-local time, static assets/absent channels zero. iTime/iFrame graph-local, updated only when rendering; iDate matches 0.3 (zero-based month); iMouse/iSampleRate remain zero. No keyboard, audio, video, webcam, volume textures, sound passes or cubemap render passes. Unsupported input kinds rejected rather than silently substituted.
- GPU binding ABI: b0 32-byte frame block, b1 optional 16-byte date, b2 optional 80-byte channel block (4 times, 4 padded resolution vectors), t3..t6/s3..s6 channel slots. D3DReflect checks binding types/dimensions/ranges and CB sizes; it does not prove semantic layout. All graph assets and shaders constructed before committing a replacement; GPU resources unbound after each pass to prevent SRV/RTV aliasing.
- Resource limits: 256 MiB package, 32 MiB per encoded face, 8 MiB bytecode per pass, up to 20 assets and 5 passes, static image dimensions <=4096, 512 MiB estimated texture storage per graph (including mips/history, excluding swapchain, driver overhead, and a concurrently retained old graph during transactional reload). 4K full-float multipass wallpapers can consume substantial VRAM; use reduced per-pass scales. Limits are safety guardrails, not performance guarantees. The packer expects trusted local shaders/assets and compiler executables; it is not a sandbox for untrusted GPU programs.

## Benchmarking

Existing pacing, pause heuristics, benchmark phases, telemetry and snapshot collision fix retained. `.swp` package copied verbatim as `<prefix>-shader.swp`, including all executable bytecode and encoded assets, prior to measurements. No compiler inside benchmark phases. Report schema version 0.4 adds `gpu_pass_ms` array (indices A,B,C,D,Image). Raw `frames.csv` adds event `gpu_pass_0`..`gpu_pass_4`; existing `gpu` events remain aggregate. `gpu_draw_ms` for native shaders remains draw-only; for graph it brackets whole graph including mip generation and intervening GPU commands, excludes Present. Individual pass measurements bracket draws only, exclude mip generation. Do not compare aggregate to sum as if identical. Shared disjoint query and bounded 16-slot ring; no synchronous timing readback or forced flush. Null/empty metrics remain so. Only allocate per-pass timestamp queries for declared graph passes when instrumented. Hot reload of a graph starts a new query ring; pending live stats samples can be lost at that transition; benchmark source is frozen. Ordinary runtime no telemetry. Use `tools/check_graph_report.py PREFIX` for raw-to-summary counts. Board watts remain aggregate GPU power; no claim of power savings.

## Binary SWP1 format

Little-endian u32 values, no implicit padding. Magic `SWP1`, asset count, pass count. Asset records: kind 2=2D or 3=cube, flags bit0=row flip, bit1=sRGB, one or six length-prefixed encoded image blobs. Pass records: ID 0..4, scale in thousandths (100..1000), four channel records (kind 0=none/1=buffer/2=2D/3=cube, index, filter 0/1/2, wrap 0/1), length-prefixed DXBC blob. Sorted by pass ID, mandatory Image at scale 1000, no trailing bytes. Package v1 has no source text or JSON metadata embedded; keep your original JSON and asset map separately for editing. Compiler cache keyed by wrapped source, compiler binaries and pipeline implementation as before.

## Validation on Windows — Codex handoff

Do not capture the desktop, launch topmost forms, change focus, lock the session, toggle display power, change Windows settings, or run long benchmarks on the user's occupied desktop. Off-screen WARP tests are authorized by this scope; any interactive checks should be coordinated with the user first. Keep validated 0.3 binary/source and record hashes. Fix concrete defects and return changes + raw evidence. No unrelated features.

1. `build.cmd` at /W4 (zero warnings target). `validate_glsl.cmd` to rerun actual 0.3 translation and off-screen ABI test; `validate_graph.cmd` for new package compiler and off-screen graph test. The latter builds a fixture with A self-history, B reading A current and C previous, C frame marker, D sampling A's generated float mip and sRGB image, Image testing 2D repeat/vflip/mipmap and all six cube faces. Four frames, 128 pixels/512 channels, tolerance +/-1 UNORM. It verifies alpha >1 preserved in intermediates, buffer scales, channel dimensions/times and reset initialization. If compiler/driver rejects RGBA32F autogen, report exact capability and error; do not silently change precision. Test repeated creation/reset and malformed package handling. Actual face gradient orientation, all sampler/texture formats and arbitrary Shadertoy shaders are not covered by this fixture.
2. Run portable tests (`tools/test_compiler.py`, `tools/test_package.py`, package_test.cpp, pacing_test.cpp, metrics_test.cpp, report_test.cpp, report_graph_test.cpp). `check_report.py` and `tools/check_graph_report.py` verify serialization. All new binaries should live in validation or a temporary directory; no installation needed.
3. Verify packer no-cache and cache reuse, missing local asset rejection, Unicode and spaces, failed pack preserves old .swp. Inspect generated HLSL/reflection if ABI fails, especially t/s register bindings and b2 layout. Try .swp with compiler and Python absent from PATH. For malformed .swp and failed hot reload verify last valid graph remains and no orphan process; successful atomic replacement resets history.
4. With permission and user-observed wallpaper only, run short bounded ordinary HLSL and single-pass GLSL smoke tests against 0.3 at matched settings; confirm no graph resources or pass timestamp events on plain input. Run bounded graph smoke and `--benchmark --repeat 1 --phase-seconds 12 --warmup 3 --output graph-smoke --no-telemetry`, only when desktop available. Confirm 5 per-pass events per accepted graph sample, aggregate >= individual and sum within timer quantization, solid phase no per-pass events, raw/summary agreement, snapshot byte-identical. Resident phase should stop drawing entirely; no catch-up bursts. Verify cancellation, no orphan. Do not run full sweeps or claim power delta with active desktop. For actual visual correctness rely on user observations.
5. Return report, exact modified source (if any), test output and generated artifacts. Record any unsupported shader or format accurately.

## Validation performed in this environment

- Python compiler orchestration 18/18; package importer 15/15; synthetic bytecode only (not executable shader code).
- Native portable package parser/graph plan, every truncation offset, malformed header/count/kind and current/previous read-index assertions passed with Clang AddressSanitizer/UBSan.
- Pacing 5/5, metrics/phase 18/18, CSV/JSON old schema fields, new aggregate/per-pass counts passed.
- Windows-specific compile, compiler/FXC execution, D3D11/WIC/graph readback, timestamp and power behavior pending. No actual hardware or real compiler tests run in this environment.

Next: after validation, test real imported wallpapers and consider additional resource types. Screensaver and Linux backend remain separate milestones. No GUI, online library or network service added.

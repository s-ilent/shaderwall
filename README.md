# ShaderWall 0.1 — experimental Windows shader wallpaper

A small native C++17 / D3D11 / DirectComposition host. No browser, networking, installer, registry changes, background service, or third-party runtime. Windows 10/11 x64, with current Windows SDK headers. **Built and smoke-tested on Windows.** MSVC 19.44.35229 with Windows SDK 10.0.26100 compiles it clean at `/W4`, and `build.cmd` produces a 351,744-byte `ShaderWall.exe`. `--preview --seconds 3` created the device on an RTX 3090 Ti, compiled the shader, presented frames, and exited zero. The pacing test passes under MSVC as well as the documented Linux toolchain. Wallpaper-mode shell embedding and the validation checklist below remain unverified.

## Build and run

Quit Strata and any other wallpaper engine first. Extract the archive, open an x64 Native Tools Command Prompt for Visual Studio (Desktop development with C++ workload and Windows SDK), and change to this directory:

```bat
build.cmd
ShaderWall.exe --preview --seconds 15
ShaderWall.exe --list
ShaderWall.exe --shader shaders\aurora.hlsl --fps 20 --scale 0.5
```

Default monitor is the primary display; use `--monitor 1` (or the index printed by `--list`) to choose a different one. One monitor per instance. `--preview` is a small ordinary borderless test window; click it and press Escape to exit, or press Ctrl+C in the console. Ctrl+C also stops wallpaper mode. `--seconds 60` makes a bounded test. Run from this directory so the default shader path resolves. No administrator rights required or recommended.

If the wallpaper covers icons, is invisible, or does anything unexpected, exit immediately. The shell embedding relies on undocumented Explorer behaviour. The program does not change the static wallpaper, but it requests a WorkerW shell layer. Restart Explorer if the desktop fails to repaint. `--preview` bypasses shell embedding for diagnosis. Display changes and destroyed host windows stop the program; restart manually. No autostart or automatic recovery yet.

## Editing shaders

Edit `shaders/aurora.hlsl` in place while running. Changes are checked every 250 ms, and a failed reload retains the previous shader. All shaders are HLSL Shader Model 5, with this Shadertoy-like contract:

```hlsl
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv = fragCoord / iResolution.xy;
    fragColor = float4(uv * .15, .025, 1);
}
```

Injected uniforms: `float3 iResolution` (internal size, z=1), `float iTime` (seconds since active rendering began, pauses excluded), `float iTimeDelta`, `uint iFrame`. Pixel coordinates start at bottom left and use pixel centres. Output is clamped to SDR RGB [0,1], alpha forced to one; Windows handles desktop HDR composition. No GLSL translation, textures, multiple passes, user includes, mouse, audio, or HDR output yet. The sample shaders intentionally use low luminance; `solid.hlsl` is a near-zero-cost diagnostic, not recommended as a permanent wallpaper.

## Performance design

- A fullscreen triangle, one shader pass, no full-resolution intermediate buffer.
- A flip-model composition swapchain at the actual internal rendering resolution. DirectComposition scales it to monitor size; DWM still has composition costs.
- Absolute minimum interval between frame starts, blocking message-aware waits, no catch-up queue. DXGI waitable frame-latency object with queue depth one, Present(1,0).
- Deadlines ride a `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` waitable timer, and each deadline is scheduled from the previous deadline rather than from the frame that just ran, so wake latency cannot accumulate into a slower cadence. Both are load-bearing: the default 15.625 ms timer quantum quantises a 50 ms wait up to 62.5 ms, which measured 16.1 FPS for a requested 20. `timeBeginPeriod` would also fix it but raises the system timer for the whole process, defeating the idle-power premise.
- At 3840x2160, scale .5 / 20 FPS = 1920x1080 / 20 FPS = 41.47 million shader pixels/s, vs 995.33 million at full 4K120 (24x reduction). This is arithmetic, not a GPU benchmark.
- Pause when the foreground window covers at least 95% of the selected monitor work area, or the session is locked / display is off. Foreground coverage is a heuristic; non-foreground occlusion, multiple partial windows and virtual desktops aren't handled. `--no-pause` disables foreground coverage only. Power/session registration depends on Windows.
- Console reports actual Present calls/s every five seconds (not actual scanned-out frame rate or GPU execution time).

## First validation on the RTX 3090 Ti

Use a separate PowerShell window to record GPU counters. Keep display settings, other applications and HDR mode unchanged. Minimize the monitoring window while measuring wallpaper mode so it doesn't trigger the foreground pause heuristic.

```powershell
nvidia-smi --query-gpu=timestamp,pstate,power.draw,clocks.gr,clocks.mem,utilization.gpu --format=csv -l 1
```

Compare at least 60 seconds for each configuration:

1. Static desktop baseline; no wallpaper engine.
2. `ShaderWall.exe --shader shaders\solid.hlsl --fps 20 --scale 0.5 --seconds 90` (minimize console).
3. Same command with `aurora.hlsl`.
4. Same command with `--fps 10 --scale 0.25`.
5. Maximize a window on the wallpaper monitor: Present rate should reach zero after transition. Restore it: rendering should resume.
6. Lock the session / let display sleep, then resume. Inspect logs; don't treat an unavailable notification as a confirmed pass.
7. Edit the shader with a syntax error: previous image should survive. Correct it: reload should succeed.
8. Confirm icons, taskbar, Win+D, clicks, and normal applications work. Exit and confirm normal wallpaper returns.

Report watts and GPU clock/P-state as well as utilization. No target power or runtime compatibility is claimed until these tests pass. Stop if the GPU is unexpectedly busy.

## Test the portable pacing functions

```bat
cl /nologo /std:c++17 /EHsc pacing_test.cpp /Fe:pacing_test.exe
pacing_test.exe
```

Linux: `c++ -std=c++17 pacing_test.cpp -o pacing_test && ./pacing_test`. Five assertions check regular and missed deadlines, minimum wait rounding, expired deadline and maximum wait. This does NOT compile or validate Windows APIs or D3D shaders.

## References

- Microsoft DXGI flip model: https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/for-best-performance--use-dxgi-flip-model
- Microsoft composition swap chain: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgifactory2-createswapchainforcomposition
- Microsoft frame latency waitable object: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_3/nf-dxgi1_3-idxgiswapchain2-getframelatencywaitableobject
- FeatherWall architecture notes on the raised desktop topology: https://github.com/RitvikDayal/featherwall/blob/main/docs/architecture.md

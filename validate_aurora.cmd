@echo off
rem Aurora numeric validation: the authored data against the original page, the
rem full combination sweep, and star sizing across render scales.
rem
rem Extended check, not part of `verify --quick` or the release gate: the sweep
rem renders 212 combinations and takes about two minutes, which is too slow to
rem run on every commit, and the gate already renders every catalogue entry. Run
rem this before a release or after touching the Aurora kernel.
rem
rem Off-screen only. The 4K timing benchmark runs separately: it needs a hardware
rem adapter and is a measurement, not a pass/fail gate. Banding is measured and
rem reported rather than asserted, because whether a gradient bands visibly is a
rem judgement the numbers cannot make alone.
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
rem The original page is not repository content, so this step is skipped rather
rem than silently passing when it is absent.
if defined SHADERWALL_AURORA_SOURCE (
  "%SHADERWALL_PYTHON%" tools\aurora_parity.py "%SHADERWALL_AURORA_SOURCE%" shaders\aurora-space.hlsl || exit /b 1
) else (
  echo Skipped authoring parity: set SHADERWALL_AURORA_SOURCE to the original aurora_v4.html.
)
build\validation\aurora_parity_test.exe shaders || exit /b 1
build\validation\aurora_star_size_test.exe shaders || exit /b 1
build\validation\aurora_banding_test.exe shaders || exit /b 1
echo Aurora numeric validation complete. No desktop attachment or presents.

@echo off
rem Build products and test executables with Zig into build\bin and build\validation.
setlocal
cd /d "%~dp0"
where zig.exe >nul 2>nul
if errorlevel 1 if exist "%ProgramFiles%\WinGet\Links\zig.exe" set "PATH=%ProgramFiles%\WinGet\Links;%PATH%"
where zig.exe >nul 2>nul
if errorlevel 1 (
  echo Zig 0.17.1 is required. Install it or add it to PATH.
  exit /b 1
)
set "ZIG_IMGUI=-Dimgui=false"
if exist third_party\imgui\manifest.json set "ZIG_IMGUI=-Dimgui=true"
rem SHADERWALL_JOBS bounds parallelism; a busy desktop can exhaust process
rem creation resources when every test executable compiles at once.
set "ZIG_JOBS="
if defined SHADERWALL_JOBS set "ZIG_JOBS=-j%SHADERWALL_JOBS%"
set "ZIG_DEVELOPER_UI=-Ddeveloper-ui=false"
if "%SHADERWALL_DEVELOPER_UI%"=="1" set "ZIG_DEVELOPER_UI=-Ddeveloper-ui=true"
rem Official builds carry the pinned DXC beside the executable so Direct3D 12 is usable. A
rem checkout without the pinned package still builds, on Direct3D 11 alone.
set "ZIG_DXC=-Ddxc-experiment=false"
if exist third_party\dxc\manifest.json set "ZIG_DXC=-Ddxc-experiment=true"
rem Only build-only accepts optional named Zig steps; no partial install.
set "ZIG_TARGETS="
if /i "%~1"=="--build-only" (
  set "SHADERWALL_NO_INSTALL=1"
  shift
)
:collect_targets
if "%~1"=="" goto run_build
if not defined SHADERWALL_NO_INSTALL (
  echo Named targets require --build-only.
  exit /b 1
)
set "ZIG_TARGETS=%ZIG_TARGETS% %~1"
shift
goto collect_targets
:run_build
set "ZIG_TEST_LIBS=-Dshared-test-libs=false"
if "%SHADERWALL_SHARED_TEST_LIBS%"=="1" set "ZIG_TEST_LIBS=-Dshared-test-libs=true"
set "ZIG_PROFILE="
if "%SHADERWALL_ZIG_PROFILE%"=="1" set "ZIG_PROFILE=--summary all --verbose-cc"
set "ZIG_ABI_SESSION=-Dshared-abi-session=false"
if "%SHADERWALL_SHARED_ABI_SESSION%"=="1" set "ZIG_ABI_SESSION=-Dshared-abi-session=true"
zig build %ZIG_TARGETS% %ZIG_TEST_LIBS% %ZIG_PROFILE% %ZIG_ABI_SESSION% --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true %ZIG_JOBS% %ZIG_IMGUI% %ZIG_DEVELOPER_UI% %ZIG_DXC% || exit /b 1
rem Staging installs into %LOCALAPPDATA%\ShaderWall\app and replaces whatever is
rem running there. Automated validation must never touch an installed
rem application, so the validate scripts pass --build-only and stop at build\bin.
rem A deliberate developer build keeps staging.
if not defined SHADERWALL_NO_INSTALL python tools\install.py || exit /b 1
exit /b 0

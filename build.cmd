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
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true %ZIG_JOBS% %ZIG_IMGUI% %ZIG_DEVELOPER_UI% || exit /b 1
rem Stage a copy so a running instance never blocks the next build.
if not defined SHADERWALL_NO_INSTALL python tools\install.py || exit /b 1
exit /b 0

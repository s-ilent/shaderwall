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
zig build --prefix build -Dtarget=x86_64-windows-gnu -Drelease=true %ZIG_IMGUI% || exit /b 1
exit /b 0

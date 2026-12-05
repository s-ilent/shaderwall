@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd || exit /b 1
)
build\validation\multi_test.exe || exit /b 1
build\validation\resolution_test.exe || exit /b 1
build\validation\multi_win_test.exe || exit /b 1
build\bin\ShaderWall.exe --multi --list || exit /b 1
build\bin\ShaderWall.exe --autostart-status || exit /b 1
echo Multi-output validation complete. No visible windows, desktop capture, foreground manipulation or startup changes.

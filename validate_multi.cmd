@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\multi_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED multi:multi_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\resolution_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED multi:resolution_test:1
)
build\validation\multi_win_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED multi:multi_win_test:1
rem A fixture profile keeps this independent of the user's own settings. Reading
rem the live profile made the check fail whenever it held a key this build does not
rem know, which is not a property of the build under test.
if not exist fixtures\validation-profile.toml (
 echo fixtures\validation-profile.toml is missing.
 exit /b 1
)
build\bin\ShaderWall.exe --multi --list --config fixtures\validation-profile.toml || exit /b 1
build\bin\ShaderWall.exe --autostart-status || exit /b 1
echo Multi-output validation complete. No visible windows, desktop capture, foreground manipulation or startup changes.

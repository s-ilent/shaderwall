@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
build\validation\saver_test.exe || exit /b 1
build\validation\saver_win_test.exe build\validation\saver-test.scr || exit /b 1
echo Screensaver policy and private preview checks complete; full-screen and config dialog not exercised.

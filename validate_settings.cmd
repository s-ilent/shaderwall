@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\settings_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED settings:settings_test:1
)
build\validation\defaults_config_test.exe shaders || exit /b 1
echo SW_VERIFY_EXECUTED settings:defaults_config_test:1
rem Every catalogue payload must also survive the library's own seeding checks,
rem or a registered wallpaper exists in the catalogue yet never reaches the gallery.
build\validation\library_seed_test.exe shaders || exit /b 1
echo SW_VERIFY_EXECUTED settings:library_seed_test:1
rem Every gate that accepts a shader payload must agree with shader_formats.h, so
rem a new format cannot be honoured by some gates and refused by others.
build\validation\format_registry_test.exe shaders || exit /b 1
echo SW_VERIFY_EXECUTED settings:format_registry_test:1
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_settings_cli.py || exit /b 1
)
rem Console text must survive non-BMP characters on both streams, whether the
rem destination is a real console or a redirect.
build\validation\console_unicode_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED settings:console_unicode_test:1
build\validation\recovery_win_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED settings:recovery_win_test:1
echo Settings validation complete. No wallpaper, foreground manipulation, or desktop capture.

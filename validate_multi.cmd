@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
build\validation\multi_test.exe || exit /b 1
build\validation\playback_policy_test.exe || exit /b 1
build\validation\wallpaper_selection_test.exe || exit /b 1
build\validation\playlist_test.exe || exit /b 1
build\validation\playlist_integration_policy_test.exe || exit /b 1
build\validation\playlist_migration_test.exe || exit /b 1
build\validation\playlist_resolution_test.exe || exit /b 1
build\validation\playlist_runtime_test.exe || exit /b 1
build\validation\playlist_toml_test.exe || exit /b 1
build\validation\resolution_test.exe || exit /b 1
build\validation\multi_win_test.exe || exit /b 1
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

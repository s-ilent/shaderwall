@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd || exit /b 1
)
build\validation\editor_test.exe "build\validation\editor-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
build\validation\library_test.exe "build\validation\library-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
build\validation\upgrade_fixture_test.exe "build\validation\upgrade-%RANDOM%-%RANDOM%.tmp" || exit /b 1
build\validation\parameter_migration_test.exe || exit /b 1
build\validation\theme_test.exe || exit /b 1
build\validation\gallery_test.exe || exit /b 1
build\validation\diagnostic_test.exe || exit /b 1
build\validation\editor_layout_test.exe || exit /b 1
build\validation\ui_layout_test.exe || exit /b 1
build\validation\ui_imgui_test.exe || exit /b 1
build\validation\defaults_config_test.exe build\bin\shaders || exit /b 1
if not exist build\bin\ShaderWallSettings.exe (
 echo Build the settings editor with build.cmd or build_settings.cmd first.
 exit /b 1
)
if not exist build\bin\defaults.toml (
 echo build\bin is missing the bundled shader catalogue. Run build.cmd.
 exit /b 1
)
if not exist build\bin\shaders\static-gradient.glsl (
 echo build\bin is missing the bundled shaders. Run build.cmd.
 exit /b 1
)
if not exist build\bin\fixtures\graph.json (
 echo build\bin is missing the test fixtures. Run build.cmd.
 exit /b 1
)
start "" /wait build\bin\ShaderWallSettings.exe --self-test-import || exit /b 1
echo PASS: hidden ImGui WARP draw, preview pixels, shader replacement, diagnostics mapping, library, offline imports, appearance presets and gallery cache. No desktop capture or settings changes.
exit /b 0

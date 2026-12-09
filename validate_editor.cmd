@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
build\validation\editor_test.exe "build\validation\editor-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
echo SW_VERIFY_EXECUTED editor:editor_test:1
build\validation\library_test.exe "build\validation\library-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
echo SW_VERIFY_EXECUTED editor:library_test:1
build\validation\upgrade_fixture_test.exe "build\validation\upgrade-%RANDOM%-%RANDOM%.tmp" || exit /b 1
echo SW_VERIFY_EXECUTED editor:upgrade_fixture_test:1
build\validation\parameter_migration_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED editor:parameter_migration_test:1
if /i not "%~3"=="--cpu-owned" (
  build\validation\theme_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED editor:theme_test:1
)
build\validation\gallery_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED editor:gallery_test:1
if /i not "%~3"=="--cpu-owned" (
  build\validation\diagnostic_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED editor:diagnostic_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\editor_layout_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED editor:editor_layout_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\ui_layout_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED editor:ui_layout_test:1
)
build\validation\ui_imgui_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED editor:ui_imgui_test:1
build\validation\ui_portable_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED editor:ui_portable_test:1
build\validation\defaults_config_test.exe build\bin\shaders || exit /b 1
echo SW_VERIFY_EXECUTED editor:defaults_config_test:1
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
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
rem The page export pins its render epoch and fixture profile, so two exports of
rem this build must be identical. This is the visual regression gate.
if not exist build\validation\pages-a mkdir build\validation\pages-a
if not exist build\validation\pages-b mkdir build\validation\pages-b
del /q build\validation\pages-a\*.png 2>nul
del /q build\validation\pages-b\*.png 2>nul
start "" /wait build\bin\ShaderWallSettings.exe --export-pages build\validation\pages-a || exit /b 1
start "" /wait build\bin\ShaderWallSettings.exe --export-pages build\validation\pages-b || exit /b 1
"%SHADERWALL_PYTHON%" tools\compare_pages.py build\validation\pages-a build\validation\pages-b page-general.png page-display-1.png page-display-2.png page-library.png page-screensaver.png page-diagnostics.png || exit /b 1
echo PASS: hidden ImGui WARP draw, preview pixels, shader replacement, diagnostics mapping, library, offline imports, appearance presets, gallery cache and reproducible page exports. No desktop capture or settings changes.
exit /b 0

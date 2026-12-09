@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
set "SW_VERIFY_CACHE=--no-cache"
if "%SHADERWALL_VERIFY_IMPORT_CACHE_MODE%"=="run-local" set "SW_VERIFY_CACHE="
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\static_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED static:static_test:1
)
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\static-gradient.glsl -o build\validation\static-gradient.dxbc %SW_VERIFY_CACHE% || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o build\validation\static-dynamic.dxbc %SW_VERIFY_CACHE% || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o build\validation\static-abi.dxbc %SW_VERIFY_CACHE% || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\graph.json --assets fixtures\assets.json -o build\validation\static-feedback.swp %SW_VERIFY_CACHE% || exit /b 1
build\validation\static_reflection_test.exe build\validation\static-gradient.dxbc build\validation\static-dynamic.dxbc build\validation\static-abi.dxbc build\validation\static-feedback.swp || exit /b 1
echo SW_VERIFY_EXECUTED static:static_reflection_test:1
rem The host-owned bindings, the animation opt-in and its ABI are policy, not
rem runtime behaviour, so they belong with static classification.
if /i not "%~3"=="--cpu-owned" (
  build\validation\static_policy_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED static:static_policy_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\animation_clock_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED static:animation_clock_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\animation_metadata_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED static:animation_metadata_test:1
)
build\validation\animation_abi_test.exe shaders || exit /b 1
echo SW_VERIFY_EXECUTED static:animation_abi_test:1
echo Static classification validation complete. No desktop attachment or presents.

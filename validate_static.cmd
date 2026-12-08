@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
build\validation\static_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\static-gradient.glsl -o build\validation\static-gradient.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o build\validation\static-dynamic.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o build\validation\static-abi.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\graph.json --assets fixtures\assets.json -o build\validation\static-feedback.swp --no-cache || exit /b 1
build\validation\static_reflection_test.exe build\validation\static-gradient.dxbc build\validation\static-dynamic.dxbc build\validation\static-abi.dxbc build\validation\static-feedback.swp || exit /b 1
rem The host-owned bindings, the animation opt-in and its ABI are policy, not
rem runtime behaviour, so they belong with static classification.
build\validation\static_policy_test.exe || exit /b 1
build\validation\animation_clock_test.exe || exit /b 1
build\validation\animation_metadata_test.exe || exit /b 1
build\validation\animation_abi_test.exe shaders || exit /b 1
echo Static classification validation complete. No desktop attachment or presents.

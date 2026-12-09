@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
set "SW_VERIFY_CACHE=--no-cache"
if "%SHADERWALL_VERIFY_IMPORT_CACHE_MODE%"=="run-local" set "SW_VERIFY_CACHE="
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_compiler.py || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o build\validation\abi-test.dxbc %SW_VERIFY_CACHE% || exit /b 1
build\validation\shader_abi_test.exe build\validation\abi-test.dxbc || exit /b 1
echo SW_VERIFY_EXECUTED glsl:shader_abi_test:1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.glsl -o build\validation\aurora.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.json -o build\validation\aurora-json.dxbc || exit /b 1
fc /b build\validation\aurora.dxbc build\validation\aurora-json.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o build\validation\gradient.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl --translate-only -o build\validation\gradient-generated.hlsl || exit /b 1
echo GLSL validation completed. No desktop capture was used.

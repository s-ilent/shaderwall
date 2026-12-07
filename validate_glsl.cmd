@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\test_compiler.py || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o build\validation\abi-test.dxbc --no-cache || exit /b 1
build\validation\shader_abi_test.exe build\validation\abi-test.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.glsl -o build\validation\aurora.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.json -o build\validation\aurora-json.dxbc || exit /b 1
fc /b build\validation\aurora.dxbc build\validation\aurora-json.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o build\validation\gradient.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl --translate-only -o build\validation\gradient-generated.hlsl || exit /b 1
echo GLSL validation completed. No desktop capture was used.

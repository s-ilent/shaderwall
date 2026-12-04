@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
"%SHADERWALL_PYTHON%" tools\test_compiler.py || exit /b 1
if not exist validation mkdir validation
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o validation\abi-test.dxbc --no-cache || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src tests\shader_abi_test.cpp /Fe:validation\shader_abi_test.exe /link d3d11.lib d3dcompiler.lib dxguid.lib || exit /b 1
validation\shader_abi_test.exe validation\abi-test.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.glsl -o validation\aurora.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\aurora.json -o validation\aurora-json.dxbc || exit /b 1
fc /b validation\aurora.dxbc validation\aurora-json.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o validation\gradient.dxbc || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl --translate-only -o validation\gradient-generated.hlsl || exit /b 1
echo GLSL validation completed. No desktop capture was used.

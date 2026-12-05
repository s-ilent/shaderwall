@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\static_test.cpp /Fe:build\validation\static_test.exe || exit /b 1
build\validation\static_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\static-gradient.glsl -o build\validation\static-gradient.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o build\validation\static-dynamic.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o build\validation\static-abi.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\graph.json --assets fixtures\assets.json -o build\validation\static-feedback.swp --no-cache || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\static_reflection_test.cpp /Fe:build\validation\static_reflection_test.exe /link d3dcompiler.lib dxguid.lib || exit /b 1
build\validation\static_reflection_test.exe build\validation\static-gradient.dxbc build\validation\static-dynamic.dxbc build\validation\static-abi.dxbc build\validation\static-feedback.swp || exit /b 1
echo Static classification validation complete. No desktop attachment or presents.

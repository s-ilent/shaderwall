@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist validation mkdir validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\static_test.cpp /Fe:validation\static_test.exe || exit /b 1
validation\static_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\static-gradient.glsl -o validation\static-gradient.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\gradient.glsl -o validation\static-dynamic.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\abi-test.glsl -o validation\static-abi.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\graph.json --assets fixtures\assets.json -o validation\static-feedback.swp --no-cache || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src tests\static_reflection_test.cpp /Fe:validation\static_reflection_test.exe /link d3dcompiler.lib dxguid.lib || exit /b 1
validation\static_reflection_test.exe validation\static-gradient.dxbc validation\static-dynamic.dxbc validation\static-abi.dxbc validation\static-feedback.swp || exit /b 1
echo Static classification validation complete. No desktop attachment or presents.

@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
"%SHADERWALL_PYTHON%" tools\test_hdr.py || exit /b 1
"%SHADERWALL_PYTHON%" tools\test_gt7.py || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\display_color_test.cpp /Fe:build\validation\display_color_test.exe || exit /b 1
build\validation\display_color_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\hdr-abi.glsl -o build\validation\hdr-abi.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\hdr-graph.json -o build\validation\hdr-graph.swp --no-cache || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\hdr_portable_test.cpp /Fe:build\validation\hdr_portable_test.exe || exit /b 1
build\validation\hdr_portable_test.exe build\validation\hdr-graph.swp || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\hdr_abi_test.cpp /Fe:build\validation\hdr_abi_test.exe /link d3d11.lib d3dcompiler.lib dxguid.lib windowscodecs.lib ole32.lib || exit /b 1
build\validation\hdr_abi_test.exe shaders\hdr-abi.hlsl build\validation\hdr-abi.dxbc build\validation\hdr-graph.swp || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\hdr_swapchain_test.cpp /Fe:build\validation\hdr_swapchain_test.exe /link d3d11.lib dxgi.lib dxguid.lib || exit /b 1
build\validation\hdr_swapchain_test.exe || exit /b 1
echo HDR shader ABI and swapchain construction validation complete. No desktop capture or foreground interaction.

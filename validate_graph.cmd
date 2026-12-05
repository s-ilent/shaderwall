@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
"%SHADERWALL_PYTHON%" tools\test_package.py || exit /b 1
"%SHADERWALL_PYTHON%" tools\make_graph_fixture.py build\validation\fixture || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py build\validation\fixture\graph.json --assets build\validation\fixture\assets.json --scale "Buffer A=0.5" -o build\validation\fixture.swp --no-cache || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\package_test.cpp /Fe:build\validation\package_test.exe || exit /b 1
build\validation\package_test.exe build\validation\fixture.swp || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\graph_abi_test.cpp /Fe:build\validation\graph_abi_test.exe /link d3d11.lib d3dcompiler.lib dxguid.lib windowscodecs.lib ole32.lib || exit /b 1
build\validation\graph_abi_test.exe build\validation\fixture.swp || exit /b 1
echo Graph validation complete. No desktop capture or foreground interaction.

@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
"%SHADERWALL_PYTHON%" tools\imgui_dependency.py verify || exit /b 1
if not exist build\obj mkdir build\obj
if not exist build\bin mkdir build\bin
set "IMGUI=third_party\imgui"
rc /nologo /d SW_SETTINGS /fo build\obj\ShaderWallSettings-version.res src\version.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD /I "%IMGUI%" /Fo:build\obj\ src\settings_editor.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_tables.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\backends\imgui_impl_win32.cpp" "%IMGUI%\backends\imgui_impl_dx11.cpp" "%IMGUI%\misc\cpp\imgui_stdlib.cpp" build\obj\ShaderWallSettings-version.res /Fe:build\bin\ShaderWallSettings.exe /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib d3dcompiler.lib user32.lib gdi32.lib dwmapi.lib imm32.lib shell32.lib ole32.lib uuid.lib advapi32.lib windowscodecs.lib dcomp.lib dxguid.lib
if errorlevel 1 exit /b 1
copy /y "%IMGUI%\LICENSE.txt" build\bin\ShaderWallSettings-ImGui-LICENSE.txt >nul || exit /b 1
exit /b 0

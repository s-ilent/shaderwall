@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
if /i not "%~1"=="--already-built" (
  call build.cmd || exit /b 1
)
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /Fo:build\obj\ tests\settings_test.cpp /Fe:build\validation\settings_test.exe || exit /b 1
build\validation\settings_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\test_settings_cli.py || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\recovery_win_test.cpp /Fe:build\validation\recovery_win_test.exe /link d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib dwmapi.lib user32.lib wtsapi32.lib psapi.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib advapi32.lib pdh.lib gdi32.lib || exit /b 1
build\validation\recovery_win_test.exe || exit /b 1
echo Settings validation complete. No wallpaper, foreground manipulation, or desktop capture.

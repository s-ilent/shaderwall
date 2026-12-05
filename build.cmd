@echo off
setlocal
cd /d "%~dp0"
where cl.exe >nul 2>nul
if errorlevel 1 (
  echo Run from an x64 Native Tools Command Prompt for Visual Studio.
  exit /b 1
)
if not exist build\obj mkdir build\obj
if not exist build\bin mkdir build\bin
rc /nologo /fo build\obj\ShaderWall-version.res src\version.rc || exit /b 1
rc /nologo /d SW_LAUNCHER /fo build\obj\ShaderWallStartup-version.res src\version.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo:build\obj\ src\main.cpp build\obj\ShaderWall-version.res /Fe:build\bin\ShaderWall.exe /link d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib dwmapi.lib user32.lib wtsapi32.lib psapi.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib advapi32.lib pdh.lib gdi32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo:build\obj\ src\startup.cpp build\obj\ShaderWallStartup-version.res /Fe:build\bin\ShaderWallStartup.exe /link /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
rc /nologo /d SW_SAVER /fo build\obj\ShaderWallSaver-version.res src\version.rc || exit /b 1
rc /nologo /fo build\obj\ShaderWallSaver-dialog.res src\saver.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo:build\obj\ src\saver.cpp build\obj\ShaderWallSaver-version.res build\obj\ShaderWallSaver-dialog.res /Fe:build\bin\ShaderWall.scr /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib user32.lib gdi32.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib comdlg32.lib advapi32.lib
if errorlevel 1 exit /b 1
xcopy /E /I /Y shaders build\bin\shaders >nul || exit /b 1
xcopy /E /I /Y fixtures build\bin\fixtures >nul || exit /b 1
if exist third_party\imgui\manifest.json (
  call build_settings.cmd
  if errorlevel 1 exit /b 1
) else (
  echo Core built into build\bin. To build the settings editor: python tools\imgui_dependency.py fetch, then build_settings.cmd.
)
exit /b 0

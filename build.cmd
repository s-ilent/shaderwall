@echo off
setlocal
cd /d "%~dp0"
where cl.exe >nul 2>nul
if errorlevel 1 (
  echo Run from an x64 Native Tools Command Prompt for Visual Studio.
  exit /b 1
)
rc /nologo /fo ShaderWall-version.res src\version.rc || exit /b 1
rc /nologo /d SW_LAUNCHER /fo ShaderWallStartup-version.res src\version.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 src\main.cpp ShaderWall-version.res /Fe:ShaderWall.exe /link d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib dwmapi.lib user32.lib wtsapi32.lib psapi.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib advapi32.lib pdh.lib gdi32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 src\startup.cpp ShaderWallStartup-version.res /Fe:ShaderWallStartup.exe /link /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
rc /nologo /d SW_SAVER /fo ShaderWallSaver-version.res src\version.rc || exit /b 1
rc /nologo /fo ShaderWallSaver-dialog.res src\saver.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 src\saver.cpp ShaderWallSaver-version.res ShaderWallSaver-dialog.res /Fe:ShaderWall.scr /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib user32.lib gdi32.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib comdlg32.lib advapi32.lib
if errorlevel 1 exit /b 1
if exist third_party\imgui\manifest.json (
  call build_settings.cmd
  if errorlevel 1 exit /b 1
) else (
  echo Core built. To build the settings editor: python tools\imgui_dependency.py fetch, then build_settings.cmd.
)
exit /b 0

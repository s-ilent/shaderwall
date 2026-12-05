@echo off
setlocal
cd /d "%~dp0"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /Fo:build\obj\ tests\saver_test.cpp /Fe:build\validation\saver_test.exe || exit /b 1
build\validation\saver_test.exe || exit /b 1
rc /nologo /d SW_SAVER /fo build\validation\saver-version.res src\version.rc || exit /b 1
rc /nologo /fo build\validation\saver-dialog.res src\saver.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DSW_SAVER_TEST /Fo:build\obj\ src\saver.cpp build\validation\saver-version.res build\validation\saver-dialog.res /Fe:build\validation\saver-test.scr /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib user32.lib gdi32.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib comdlg32.lib advapi32.lib || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src /Fo:build\obj\ tests\saver_win_test.cpp /Fe:build\validation\saver_win_test.exe /link user32.lib || exit /b 1
build\validation\saver_win_test.exe build\validation\saver-test.scr || exit /b 1
echo Screensaver policy and private preview checks complete; full-screen and config dialog not exercised.

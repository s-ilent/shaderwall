@echo off
setlocal
cd /d "%~dp0"
if not exist validation mkdir validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src tests\saver_test.cpp /Fe:validation\saver_test.exe || exit /b 1
validation\saver_test.exe || exit /b 1
rc /nologo /d SW_SAVER /fo validation\saver-version.res src\version.rc || exit /b 1
rc /nologo /fo validation\saver-dialog.res src\saver.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DSW_SAVER_TEST src\saver.cpp validation\saver-version.res validation\saver-dialog.res /Fe:validation\saver-test.scr /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib dcomp.lib d3dcompiler.lib dxguid.lib user32.lib gdi32.lib windowscodecs.lib ole32.lib shell32.lib uuid.lib comdlg32.lib advapi32.lib || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src tests\saver_win_test.cpp /Fe:validation\saver_win_test.exe /link user32.lib || exit /b 1
validation\saver_win_test.exe validation\saver-test.scr || exit /b 1
echo Screensaver policy and private preview checks complete; full-screen and config dialog not exercised.

@echo off
setlocal
cd /d "%~dp0"
if not exist validation mkdir validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src tests\performance_test.cpp /Fe:validation\performance_test.exe || exit /b 1
validation\performance_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src tests\performance_win_test.cpp /Fe:validation\performance_win_test.exe /link shell32.lib dwmapi.lib user32.lib pdh.lib || exit /b 1
validation\performance_win_test.exe || exit /b 1
rem Build the fixture if needed, and never rely on an older test executable.
if not exist validation\fixture.swp (
  call validate_graph.cmd || exit /b 1
)
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I src tests\graph_abi_test.cpp /Fe:validation\graph_abi_test.exe /link d3d11.lib d3dcompiler.lib dxguid.lib windowscodecs.lib ole32.lib || exit /b 1
validation\graph_abi_test.exe validation\fixture.swp --aggregate-timing || exit /b 1
echo Performance policy validation complete. No desktop changes.

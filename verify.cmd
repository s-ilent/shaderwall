@echo off
rem ShaderWall verification entry point. Enters a real MSVC environment when one
rem is available, then defers to verify.py. Override SHADERWALL_VCVARS,
rem SHADERWALL_LLVM or SHADERWALL_PYTHON to use another installation.
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not defined SHADERWALL_VCVARS if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "SHADERWALL_VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined SHADERWALL_VCVARS if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" set "SHADERWALL_VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
if not defined SHADERWALL_VCVARS if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" set "SHADERWALL_VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
if not defined SHADERWALL_VCVARS if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "SHADERWALL_VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if defined SHADERWALL_VCVARS if exist "%SHADERWALL_VCVARS%" call "%SHADERWALL_VCVARS%" >nul 2>&1
if defined SHADERWALL_LLVM if exist "%SHADERWALL_LLVM%\bin" set "PATH=%SHADERWALL_LLVM%\bin;%PATH%"
"%SHADERWALL_PYTHON%" tools\verify.py %*
exit /b %errorlevel%

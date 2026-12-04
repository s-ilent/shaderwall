@echo off
rem ShaderWall verification entry point. Sets the real MSVC environment so the
rem syntax stage compiles exactly as the build does, then defers to verify.py.
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_VCVARS set "SHADERWALL_VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if exist "%SHADERWALL_VCVARS%" call "%SHADERWALL_VCVARS%" >nul 2>&1
set "PATH=C:\Tools\llvm-23.1.5\bin;%PATH%"
"%SHADERWALL_PYTHON%" tools\verify.py %*
exit /b %errorlevel%

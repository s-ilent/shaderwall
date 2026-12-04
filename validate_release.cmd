@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if "%~1"=="" (
 echo Usage: validate_release.cmd NEW_OUTPUT_DIRECTORY
 exit /b 2
)
"%SHADERWALL_PYTHON%" tools\release_gate.py --out "%~1"
exit /b %errorlevel%

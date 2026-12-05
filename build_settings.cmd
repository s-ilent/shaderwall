@echo off
rem Build everything with the settings editor enabled. build.cmd detects the fetched dependency.
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if not exist third_party\imgui\manifest.json (
  "%SHADERWALL_PYTHON%" tools\imgui_dependency.py fetch || exit /b 1
)
call build.cmd || exit /b 1
exit /b 0

@echo off
rem Recreate the Start menu shortcut for the installed build.
rem The target is ShaderWallStartup.exe: it is a GUI-subsystem launcher, so no
rem console window appears, and it starts ShaderWall with --multi --tray --quiet.
setlocal
set "LINK=%APPDATA%\Microsoft\Windows\Start Menu\Programs\ShaderWall.lnk"
set "APP=%LOCALAPPDATA%\ShaderWall\app\ShaderWallStartup.exe"
if not exist "%APP%" (
  echo ShaderWall is not installed. Run build.cmd first.
  exit /b 1
)
powershell -NoProfile -Command "$ws = New-Object -ComObject WScript.Shell; $sc = $ws.CreateShortcut('%LINK%'); $sc.TargetPath = '%APP%'; $sc.WorkingDirectory = Split-Path '%APP%' -Parent; $sc.Description = 'ShaderWall shader wallpaper'; $sc.IconLocation = '%APP%,0'; $sc.Save()"
if errorlevel 1 exit /b 1
echo Shortcut: %LINK%
exit /b 0

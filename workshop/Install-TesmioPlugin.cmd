@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-TesmioPlugin.ps1"
set "installExitCode=%ERRORLEVEL%"
echo.
pause
exit /b %installExitCode%

@echo off
setlocal
call "%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 exit /b %errorlevel%

cd /d "%~dp0"
cmake --preset windows-x64
if errorlevel 1 exit /b %errorlevel%

cmake --build --preset windows-x64
exit /b %errorlevel%

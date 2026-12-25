@echo off
setlocal
cd /d "%~dp0\..\.."
set "AIR_VS=%~1"
if not defined AIR_VS set "AIR_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%AIR_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "AIR_OUT=.codex-work\cube-rig-air-contact"
if not exist "%AIR_OUT%" mkdir "%AIR_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%AIR_OUT%\\" /Fe:"%AIR_OUT%\air.exe" Tools\NativeTests\CubeRigAirContactTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%AIR_OUT%\air.exe"
exit /b %errorlevel%

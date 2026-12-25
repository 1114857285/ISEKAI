@echo off
setlocal
cd /d "%~dp0\..\.."
set "SETTLE_VS=%~1"
if not defined SETTLE_VS set "SETTLE_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%SETTLE_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SETTLE_OUT=.codex-work\cube-rig-armed-settle"
if not exist "%SETTLE_OUT%" mkdir "%SETTLE_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%SETTLE_OUT%\settle.obj" /Fe:"%SETTLE_OUT%\settle.exe" Tools\NativeTests\CubeRigRunSettleTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SETTLE_OUT%\settle.exe"
exit /b %errorlevel%

@echo off
setlocal
cd /d "%~dp0\..\.."
set "DEFEAT_VS=%~1"
if not defined DEFEAT_VS set "DEFEAT_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%DEFEAT_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "DEFEAT_OUT=.codex-work\cube-rig-defeat-direction"
if not exist "%DEFEAT_OUT%" mkdir "%DEFEAT_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%DEFEAT_OUT%\defeat.obj" /Fe:"%DEFEAT_OUT%\defeat.exe" Tools\NativeTests\CubeRigDefeatDirectionTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%DEFEAT_OUT%\defeat.exe"
exit /b %errorlevel%

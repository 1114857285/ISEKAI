@echo off
setlocal
cd /d "%~dp0\..\.."
set "TURN_VS=%~1"
if not defined TURN_VS set "TURN_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%TURN_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "TURN_OUT=.codex-work\cube-rig-ground-turn"
if not exist "%TURN_OUT%" mkdir "%TURN_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%TURN_OUT%\turn.obj" /Fe:"%TURN_OUT%\turn.exe" Tools\NativeTests\CubeRigGroundedTurnTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%TURN_OUT%\turn.exe"
exit /b %errorlevel%

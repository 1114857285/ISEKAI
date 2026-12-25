@echo off
setlocal
cd /d "%~dp0\..\.."
set "FREE_ARM_VS=%~1"
if not defined FREE_ARM_VS set "FREE_ARM_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%FREE_ARM_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "FREE_ARM_OUT=.codex-work\cube-rig-free-sword-arm"
if not exist "%FREE_ARM_OUT%" mkdir "%FREE_ARM_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%FREE_ARM_OUT%\arm.obj" /Fe:"%FREE_ARM_OUT%\arm.exe" Tools\NativeTests\CubeRigFreeSwordArmTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%FREE_ARM_OUT%\arm.exe"
exit /b %errorlevel%

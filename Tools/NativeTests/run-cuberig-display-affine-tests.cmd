@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "RIG_OUT=.codex-work\cuberig-display-affine"
if not exist "%RIG_OUT%" mkdir "%RIG_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /WX /Fo"%RIG_OUT%\equivalence.obj" /Fe"%RIG_OUT%\equivalence.exe" Tools\NativeTests\CubeRigDisplayLocalAffineTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\equivalence.exe"
exit /b %errorlevel%

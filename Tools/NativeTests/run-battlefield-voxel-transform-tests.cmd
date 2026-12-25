@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "TRANSFORM_OUT=.codex-work\battlefield-voxel-transform"
if not exist "%TRANSFORM_OUT%" mkdir "%TRANSFORM_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%TRANSFORM_OUT%\transform.obj" /Fe"%TRANSFORM_OUT%\transform.exe" Tools\NativeTests\BattlefieldVoxelLocalTransformTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%TRANSFORM_OUT%\transform.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%TRANSFORM_OUT%\pose-cache.obj" /Fe"%TRANSFORM_OUT%\pose-cache.exe" Tools\NativeTests\BattlefieldPoseEpochStorageTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%TRANSFORM_OUT%\pose-cache.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%TRANSFORM_OUT%\cycle-cache.obj" /Fe"%TRANSFORM_OUT%\cycle-cache.exe" Tools\NativeTests\CubeRigBattlefieldCycleCacheTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%TRANSFORM_OUT%\cycle-cache.exe"
exit /b %errorlevel%

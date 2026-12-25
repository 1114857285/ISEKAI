@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "GLTF_OUT=.codex-work\gltf-opaque-order"
if not exist "%GLTF_OUT%" mkdir "%GLTF_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /WX /Fo"%GLTF_OUT%\order.obj" /Fe"%GLTF_OUT%\order.exe" Tools\NativeTests\GltfOpaqueSubmissionPlanTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%GLTF_OUT%\order.exe"
exit /b %errorlevel%

@echo off
setlocal
cd /d "%~dp0\..\.."
rem Explicit SOURCE integration validation, not installation or Runtime proof.
set "PUBLISHER=%~1"
if not defined PUBLISHER set "PUBLISHER=D:\HAL\DX22\dx11pbr\Direct3D12PBRRenderingC"
set "VSROOT=%~2"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
if not exist "%VSROOT%\Common7\Tools\VsDevCmd.bat" exit /b 2
if not exist "%PUBLISHER%\AiNativeEditorProperty.h" exit /b 2
if not exist "%PUBLISHER%\AiNativeProjectAdapterContract.cpp" exit /b 2
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\mesh-tint-adapter" mkdir ".codex-work\mesh-tint-adapter"
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%PUBLISHER%" /I. /Fo.codex-work/mesh-tint-adapter/ /Fe.codex-work/mesh-tint-adapter/adapter-tests.exe Tools/NativeTests/IsekaiAiNativeMeshTintAdapterTests.cpp IsekaiAiNativeProjectAdapter.cpp "%PUBLISHER%/AiNativeProjectAdapterContract.cpp" "%PUBLISHER%/AiNativeStableProfile.cpp" "%PUBLISHER%/AiLevelSpatialAuthoringKernel.cpp" >.codex-work/mesh-tint-adapter/compile.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\mesh-tint-adapter\compile.log"
if not "%RESULT%"=="0" exit /b %RESULT%
".codex-work\mesh-tint-adapter\adapter-tests.exe" >.codex-work/mesh-tint-adapter/run.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\mesh-tint-adapter\run.log"
exit /b %RESULT%

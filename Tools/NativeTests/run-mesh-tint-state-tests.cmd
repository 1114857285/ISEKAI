@echo off
setlocal
cd /d "%~dp0\..\.."
set "PUBLISHER=%~1"
if not defined PUBLISHER set "PUBLISHER=D:\HAL\DX22\dx11pbr\Direct3D12PBRRenderingC"
call "D:\Program Files\Microsoft Visual Studio\2026\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\glb-tint222" mkdir ".codex-work\glb-tint222"
rem Pure ownership/state fixture; no actual Editor world, rendering, API or GPU.
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /I"%PUBLISHER%" /Fo.codex-work/glb-tint222/state-tests.obj /Fe.codex-work/glb-tint222/state-tests.exe Tools\NativeTests\IsekaiAiNativeMeshTintTests.cpp
if errorlevel 1 exit /b %errorlevel%
.codex-work\glb-tint222\state-tests.exe
exit /b %errorlevel%

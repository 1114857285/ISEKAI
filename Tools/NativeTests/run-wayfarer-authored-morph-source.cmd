@echo off
setlocal
if "%~1"=="" exit /b 1
set "WAYFARER_MORPH_GLB=%~f1"
cd /d "%~dp0\..\.."
set "WAYFARER_MORPH_VS=%~2"
if not defined WAYFARER_MORPH_VS set "WAYFARER_MORPH_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%WAYFARER_MORPH_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
for /f "delims=" %%I in ('node -p "require('node:crypto').randomUUID()"') do set "WAYFARER_MORPH_CHECK=%%I"
if not defined WAYFARER_MORPH_CHECK exit /b 1
set "WAYFARER_MORPH_OUT=.codex-work\wayfarer-morph-source-%WAYFARER_MORPH_CHECK%"
if exist "%WAYFARER_MORPH_OUT%" exit /b 1
mkdir "%WAYFARER_MORPH_OUT%" || exit /b 1
pushd "%WAYFARER_MORPH_OUT%" || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /W3 /WX /c ..\..\CgltfLoader.cpp ..\..\RuntimeEnvironment.cpp || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /WX /Fe:wayfarer-morph-source.exe ..\..\Tools\NativeTests\WayfarerAuthoredMorphSourceTests.cpp CgltfLoader.obj RuntimeEnvironment.obj || exit /b 1
set "DX12_GLTF_LOAD_MORPH_TARGETS=0"
wayfarer-morph-source.exe "%WAYFARER_MORPH_GLB%" || exit /b 1
popd

@echo off
setlocal
cd /d "%~dp0\..\.."
set "POSE_BLEND_VS=%~1"
if not defined POSE_BLEND_VS set "POSE_BLEND_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%POSE_BLEND_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
for /f "delims=" %%I in ('node -p "require('node:crypto').randomUUID()"') do set "POSE_BLEND_ID=%%I"
if not defined POSE_BLEND_ID exit /b 1
set "POSE_BLEND_OUT=.codex-work\gltf-local-pose-blend-%POSE_BLEND_ID%"
if exist "%POSE_BLEND_OUT%" exit /b 1
mkdir "%POSE_BLEND_OUT%" || exit /b 1
pushd "%POSE_BLEND_OUT%" || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /W3 /WX /c ..\..\CgltfLoader.cpp ..\..\RuntimeEnvironment.cpp || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /WX /Fe:pose-blend.exe ..\..\Tools\NativeTests\CgltfLocalPoseBlendTests.cpp CgltfLoader.obj RuntimeEnvironment.obj || exit /b 1
pose-blend.exe || exit /b 1
popd

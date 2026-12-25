@echo off
setlocal
cd /d "%~dp0\..\.."
set "BOW_DRAW_VS=%~1"
if not defined BOW_DRAW_VS set "BOW_DRAW_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%BOW_DRAW_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "BOW_DRAW_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined BOW_DRAW_SDK exit /b 1
set "BOW_DRAW_OUT=.codex-work\cube-rig-bow-draw"
if not exist "%BOW_DRAW_OUT%" mkdir "%BOW_DRAW_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%BOW_DRAW_SDK%" /Fo:"%BOW_DRAW_OUT%\bow-draw.obj" /Fe:"%BOW_DRAW_OUT%\bow-draw.exe" Tools\NativeTests\CubeRigBowDrawTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%BOW_DRAW_OUT%\bow-draw.exe"
exit /b %errorlevel%

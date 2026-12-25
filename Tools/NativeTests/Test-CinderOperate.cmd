@echo off
setlocal
cd /d "%~dp0\..\.."
set "CINDER_TEST_VS=%~1"
if not defined CINDER_TEST_VS set "CINDER_TEST_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%CINDER_TEST_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "CINDER_TEST_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined CINDER_TEST_SDK exit /b 1
set "CINDER_TEST_OUT=.codex-work\cinder-operate-cue"
if not exist "%CINDER_TEST_OUT%" mkdir "%CINDER_TEST_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%CINDER_TEST_SDK%" /Fo:"%CINDER_TEST_OUT%\cue.obj" /Fe:"%CINDER_TEST_OUT%\cue.exe" Tools\NativeTests\CubeRigCinderOperateTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%CINDER_TEST_OUT%\cue.exe"
exit /b %errorlevel%

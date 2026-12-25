@echo off
setlocal
cd /d "%~dp0\..\.."
set "MISTBANK_FRONT_VSROOT=%~1"
if not defined MISTBANK_FRONT_VSROOT set "MISTBANK_FRONT_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%MISTBANK_FRONT_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "MISTBANK_FRONT_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined MISTBANK_FRONT_SDK exit /b 1
set "MISTBANK_FRONT_OUT=.codex-work\mistbank-south-front-tests"
if not exist "%MISTBANK_FRONT_OUT%" mkdir "%MISTBANK_FRONT_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%MISTBANK_FRONT_SDK%" /Fo:"%MISTBANK_FRONT_OUT%\front.obj" /Fe:"%MISTBANK_FRONT_OUT%\front.exe" Tools\NativeTests\IsekaiMistbankSouthFrontTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_FRONT_OUT%\front.exe"
exit /b %errorlevel%

@echo off
setlocal
cd /d "%~dp0\..\.."
set "MISTBANK_BOW_VSROOT=%~1"
if not defined MISTBANK_BOW_VSROOT set "MISTBANK_BOW_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%MISTBANK_BOW_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "MISTBANK_BOW_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined MISTBANK_BOW_SDK exit /b 1
set "MISTBANK_BOW_OUT=.codex-work\mistbank-bow-supply-native"
if not exist "%MISTBANK_BOW_OUT%" mkdir "%MISTBANK_BOW_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%MISTBANK_BOW_SDK%" /Fo:"%MISTBANK_BOW_OUT%\supply.obj" /Fe:"%MISTBANK_BOW_OUT%\supply.exe" Tools\NativeTests\IsekaiMistbankBowSupplyTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_BOW_OUT%\supply.exe"
exit /b %errorlevel%

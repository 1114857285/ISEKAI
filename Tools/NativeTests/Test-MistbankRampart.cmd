@echo off
setlocal
cd /d "%~dp0\..\.."
set "MISTBANK_RAMPART_VSROOT=%~1"
if not defined MISTBANK_RAMPART_VSROOT set "MISTBANK_RAMPART_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%MISTBANK_RAMPART_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "MISTBANK_RAMPART_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined MISTBANK_RAMPART_SDK exit /b 1
set "MISTBANK_RAMPART_OUT=.codex-work\mistbank-rampart-native"
if not exist "%MISTBANK_RAMPART_OUT%" mkdir "%MISTBANK_RAMPART_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%MISTBANK_RAMPART_SDK%" /Fo:"%MISTBANK_RAMPART_OUT%\rampart.obj" /Fe:"%MISTBANK_RAMPART_OUT%\rampart.exe" Tools\NativeTests\IsekaiMistbankRampartTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_RAMPART_OUT%\rampart.exe"
exit /b %errorlevel%

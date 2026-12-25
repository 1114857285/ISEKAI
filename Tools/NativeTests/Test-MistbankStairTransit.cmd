@echo off
setlocal
cd /d "%~dp0\..\.."
set "MISTBANK_STAIR_VSROOT=%~1"
if not defined MISTBANK_STAIR_VSROOT set "MISTBANK_STAIR_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%MISTBANK_STAIR_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "MISTBANK_STAIR_SDK=ThirdParty\AiNativeSdk\packages\%%V\include"
if not defined MISTBANK_STAIR_SDK exit /b 1
set "MISTBANK_STAIR_OUT=.codex-work\mistbank-stair-transit"
if not exist "%MISTBANK_STAIR_OUT%" mkdir "%MISTBANK_STAIR_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%MISTBANK_STAIR_SDK%" /Fo:"%MISTBANK_STAIR_OUT%\stair.obj" /Fe:"%MISTBANK_STAIR_OUT%\stair.exe" Tools\NativeTests\IsekaiMistbankStairTransitTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_STAIR_OUT%\stair.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Fo:"%MISTBANK_STAIR_OUT%\entry.obj" /Fe:"%MISTBANK_STAIR_OUT%\entry.exe" Tools\NativeTests\IsekaiCastleAssaultFlowTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_STAIR_OUT%\entry.exe"
exit /b %errorlevel%

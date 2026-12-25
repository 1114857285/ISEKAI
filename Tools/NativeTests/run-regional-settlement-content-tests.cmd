@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "BINDOUT=.codex-work\settlement-loader-tests"
set "ACTIVE_SDK="
for /f "delims=" %%I in ('node -p "require('./ThirdParty/AiNativeSdk/ainative-sdk.lock.json').packagePath"') do set "ACTIVE_SDK=%%I"
if not defined ACTIVE_SDK exit /b 1
if not exist "%ACTIVE_SDK%\include\AiNativeFixtureLighting.h" exit /b 1
if not exist "%BINDOUT%" mkdir "%BINDOUT%"
if errorlevel 1 exit /b %errorlevel%
pushd "%BINDOUT%"
cl /nologo /std:c++20 /Zc:__cplusplus /utf-8 /EHsc /O2 /MT /W4 /I"..\..\%ACTIVE_SDK%\include" /Fe:loader-audit.exe ..\..\IsekaiRegionalSettlementContent.cpp ..\..\Tools\NativeTests\RegionalSettlementContentTests.cpp
if errorlevel 1 exit /b %errorlevel%
popd
node "Docs\IsekaiSandbox\Settlements\Design\audit-loader.mjs" "%BINDOUT%\loader-audit.exe"
exit /b %errorlevel%

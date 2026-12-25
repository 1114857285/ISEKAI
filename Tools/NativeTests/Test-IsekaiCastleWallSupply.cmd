@echo off
setlocal
cd /d "%~dp0\..\.."
set "SIEGE_SUPPLY_VS=%~1"
if not defined SIEGE_SUPPLY_VS set "SIEGE_SUPPLY_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_SUPPLY_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SIEGE_SUPPLY_OUT=.codex-work\siege-wall-supply-source-test"
if not exist "%SIEGE_SUPPLY_OUT%" mkdir "%SIEGE_SUPPLY_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /IThirdParty\AiNativeSdk\packages\0.10.273\include /Fo:"%SIEGE_SUPPLY_OUT%\supply.obj" /Fe:"%SIEGE_SUPPLY_OUT%\supply.exe" Tools\NativeTests\IsekaiCastleWallSupplyTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_SUPPLY_OUT%\supply.exe"
exit /b %errorlevel%

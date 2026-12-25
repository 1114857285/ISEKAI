@echo off
setlocal
cd /d "%~dp0\..\.."
set "CITY_BATTERY_VS=%~1"
if not defined CITY_BATTERY_VS set "CITY_BATTERY_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%CITY_BATTERY_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
set "CITY_BATTERY_SDK="
for /f "delims=" %%P in ('node -p "require('./ThirdParty/AiNativeSdk/ainative-sdk.lock.json').packagePath"') do set "CITY_BATTERY_SDK=%%P"
if not defined CITY_BATTERY_SDK exit /b 2
if not exist "%CITY_BATTERY_SDK%\include\AiNativeFixtureLighting.h" exit /b 2
set "CITY_BATTERY_RUN="
for /f "delims=" %%P in ('node -p "require('node:crypto').randomUUID()"') do set "CITY_BATTERY_RUN=%%P"
if not defined CITY_BATTERY_RUN exit /b 1
set "CITY_BATTERY_OUT=.codex-work\mistbank-battery-%CITY_BATTERY_RUN%"
mkdir "%CITY_BATTERY_OUT%"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /permissive- /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%CITY_BATTERY_SDK%\include" /Fo:"%CITY_BATTERY_OUT%\battery.obj" /Fe:"%CITY_BATTERY_OUT%\battery.exe" Tools\NativeTests\IsekaiMistbankDefenseBatteryTests.cpp
if errorlevel 1 exit /b 1
if not exist "%CITY_BATTERY_OUT%\battery.exe" exit /b 1
"%CITY_BATTERY_OUT%\battery.exe"
if errorlevel 1 exit /b 1
echo MISTBANK_BATTERY_FRESH=%CITY_BATTERY_RUN%

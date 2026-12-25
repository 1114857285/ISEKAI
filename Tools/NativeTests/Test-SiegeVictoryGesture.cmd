@echo off
setlocal
cd /d "%~dp0\..\.."
set "VICTORY_VS=%~1"
if not defined VICTORY_VS set "VICTORY_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%VICTORY_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
set "VICTORY_RUN="
for /f "delims=" %%P in ('node -p "require('node:crypto').randomUUID()"') do set "VICTORY_RUN=%%P"
if not defined VICTORY_RUN exit /b 1
set "VICTORY_OUT=.codex-work\siege-victory-gesture-%VICTORY_RUN%"
mkdir "%VICTORY_OUT%"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /permissive- /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%VICTORY_OUT%\gesture.obj" /Fe:"%VICTORY_OUT%\gesture.exe" Tools\NativeTests\SiegeVictoryGestureTests.cpp
if errorlevel 1 exit /b 1
if not exist "%VICTORY_OUT%\gesture.exe" exit /b 1
"%VICTORY_OUT%\gesture.exe"
if errorlevel 1 exit /b 1
echo SIEGE_VICTORY_FRESH=%VICTORY_RUN%

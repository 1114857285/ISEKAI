@echo off
setlocal
cd /d "%~dp0..\.."
set "SIEGE_BRIEFING_VSROOT=%~1"
if not defined SIEGE_BRIEFING_VSROOT set "SIEGE_BRIEFING_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_BRIEFING_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SIEGE_BRIEFING_OUT=.codex-work\siege-briefing"
if not exist "%SIEGE_BRIEFING_OUT%" mkdir "%SIEGE_BRIEFING_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_BRIEFING_OUT%\briefing.obj" /Fe:"%SIEGE_BRIEFING_OUT%\briefing.exe" Tools\NativeTests\IsekaiCastleBriefingTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_BRIEFING_OUT%\briefing.exe"
exit /b %errorlevel%

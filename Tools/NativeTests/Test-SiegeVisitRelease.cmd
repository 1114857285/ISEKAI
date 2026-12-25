@echo off
setlocal
cd /d "%~dp0..\.."
set "SIEGE_VISIT_VSROOT=%~1"
if not defined SIEGE_VISIT_VSROOT set "SIEGE_VISIT_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_VISIT_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SIEGE_VISIT_CHECK_OUT=.codex-work\siege-visit-release"
if not exist "%SIEGE_VISIT_CHECK_OUT%" mkdir "%SIEGE_VISIT_CHECK_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_VISIT_CHECK_OUT%\release.obj" /Fe:"%SIEGE_VISIT_CHECK_OUT%\release.exe" Tools\NativeTests\IsekaiCastleVisitReleaseTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_VISIT_CHECK_OUT%\release.exe"
exit /b %errorlevel%

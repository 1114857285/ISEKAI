@echo off
setlocal
cd /d "%~dp0..\.."
set "SIEGE_FIXED_VSROOT=%~1"
if not defined SIEGE_FIXED_VSROOT set "SIEGE_FIXED_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_FIXED_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SIEGE_FIXED_CHECK_OUT=.codex-work\siege-fixed-station"
if not exist "%SIEGE_FIXED_CHECK_OUT%" mkdir "%SIEGE_FIXED_CHECK_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_FIXED_CHECK_OUT%\fixed.obj" /Fe:"%SIEGE_FIXED_CHECK_OUT%\fixed.exe" Tools\NativeTests\IsekaiCastleFixedStationTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_FIXED_CHECK_OUT%\fixed.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_FIXED_CHECK_OUT%\aim.obj" /Fe:"%SIEGE_FIXED_CHECK_OUT%\aim.exe" Tools\NativeTests\IsekaiCastleSiegeAimTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_FIXED_CHECK_OUT%\aim.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_FIXED_CHECK_OUT%\march.obj" /Fe:"%SIEGE_FIXED_CHECK_OUT%\march.exe" Tools\NativeTests\IsekaiCastleWorkMarchTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_FIXED_CHECK_OUT%\march.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_FIXED_CHECK_OUT%\feedback.obj" /Fe:"%SIEGE_FIXED_CHECK_OUT%\feedback.exe" Tools\NativeTests\IsekaiCastleWorksFeedbackTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SIEGE_FIXED_CHECK_OUT%\feedback.exe"
exit /b %errorlevel%

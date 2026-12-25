@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "TESTOUT=.codex-work\siege-round-tests"
if not exist "%TESTOUT%" mkdir "%TESTOUT%"
if errorlevel 1 exit /b %errorlevel%
pushd "%TESTOUT%"
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fe:rules.exe ..\..\Tools\NativeTests\IsekaiSiegeRoundTests.cpp
if errorlevel 1 exit /b %errorlevel%
rules.exe
exit /b %errorlevel%

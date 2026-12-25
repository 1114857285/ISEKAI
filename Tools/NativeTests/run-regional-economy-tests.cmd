@echo off
setlocal
cd /d "%~dp0\..\.."
rem Pure game-owned rule and save-codec tests; no SDK, Scene or game runtime.
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
if not exist "%VSROOT%\Common7\Tools\VsDevCmd.bat" (
    echo Regional economy tests: Visual Studio tools not found. Pass the install root as argument 1.
    exit /b 2
)
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\regional-economy-native" mkdir ".codex-work\regional-economy-native"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /DNOMINMAX /Fo.codex-work/regional-economy-native/RegionalEconomyTests.obj /Fe.codex-work/regional-economy-native/regional-economy-tests.exe Tools\NativeTests\RegionalEconomyTests.cpp
if errorlevel 1 exit /b %errorlevel%
.codex-work\regional-economy-native\regional-economy-tests.exe
exit /b %errorlevel%

@echo off
setlocal
cd /d "%~dp0..\.."
set "ADMISSION_VSROOT=%~1"
if not defined ADMISSION_VSROOT set "ADMISSION_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%ADMISSION_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "ADMISSION_OUT=.codex-work\siege-admission-assets"
if not exist "%ADMISSION_OUT%" mkdir "%ADMISSION_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%ADMISSION_OUT%\assets.obj" /Fe:"%ADMISSION_OUT%\assets.exe" Tools\NativeTests\IsekaiSiegeAdmissionAssetTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%ADMISSION_OUT%\assets.exe"
exit /b %errorlevel%

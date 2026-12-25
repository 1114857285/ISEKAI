@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "CONTACT_OUT=.codex-work\character-contact"
if not exist "%CONTACT_OUT%" mkdir "%CONTACT_OUT%"
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%v in (`powershell -NoProfile -Command "([xml](Get-Content -Raw ThirdParty/AiNativeSdk/AiNativeSdk.version.props)).Project.PropertyGroup.AiNativeSdkVersion"`) do set "CONTACT_SDK=ThirdParty\AiNativeSdk\packages\%%v\include"
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /I"%CONTACT_SDK%" /Fo"%CONTACT_OUT%\test.obj" /Fe"%CONTACT_OUT%\test.exe" Tests\CharacterContactExecutionTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%CONTACT_OUT%\test.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /Fo"%CONTACT_OUT%\body.obj" /Fe"%CONTACT_OUT%\body.exe" Tests\CharacterBodyContactTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%CONTACT_OUT%\body.exe"
exit /b %errorlevel%

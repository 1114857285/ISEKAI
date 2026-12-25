@echo off
setlocal
cd /d "%~dp0\..\.."
set "MISTBANK_LOC_VSROOT=%~1"
if not defined MISTBANK_LOC_VSROOT set "MISTBANK_LOC_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%MISTBANK_LOC_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "MISTBANK_LOC_OUT=.codex-work\mistbank-location"
if not exist "%MISTBANK_LOC_OUT%" mkdir "%MISTBANK_LOC_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /IThirdParty\AiNativeSdk\packages\0.10.273\include /Fo:"%MISTBANK_LOC_OUT%\loc.obj" /Fe:"%MISTBANK_LOC_OUT%\loc.exe" Tools\NativeTests\IsekaiMistbankLocationTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%MISTBANK_LOC_OUT%\loc.exe"
exit /b %errorlevel%

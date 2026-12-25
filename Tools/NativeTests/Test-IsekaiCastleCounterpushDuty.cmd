@echo off
setlocal
cd /d "%~dp0\..\.."
set "SORTIE_VS=%~1"
if not defined SORTIE_VS set "SORTIE_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%SORTIE_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "SORTIE_OUT=.codex-work\siege-counterpush-duty-test"
if not exist "%SORTIE_OUT%" mkdir "%SORTIE_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /IThirdParty\AiNativeSdk\packages\0.10.273\include /Fo:"%SORTIE_OUT%\sortie.obj" /Fe:"%SORTIE_OUT%\sortie.exe" Tools\NativeTests\IsekaiCastleCounterpushRecallTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%SORTIE_OUT%\sortie.exe"
exit /b %errorlevel%

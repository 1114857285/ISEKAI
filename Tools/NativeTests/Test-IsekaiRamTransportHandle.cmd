@echo off
setlocal
cd /d "%~dp0\..\.."
set "RAM_ART_VS=%~1"
if not defined RAM_ART_VS set "RAM_ART_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%RAM_ART_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "RAM_ART_OUT=.codex-work\ram-transport-handle-tests"
if not exist "%RAM_ART_OUT%" mkdir "%RAM_ART_OUT%"
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%RAM_ART_OUT%\\" /Fe:"%RAM_ART_OUT%\ram-art.exe" Tools\NativeTests\IsekaiRamTransportHandleTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RAM_ART_OUT%\ram-art.exe"
exit /b %errorlevel%

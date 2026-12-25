@echo off
setlocal
cd /d "%~dp0\..\.."
set "ANCESTRY_VS=%~1"
if not defined ANCESTRY_VS set "ANCESTRY_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%ANCESTRY_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "ANCESTRY_OUT=.codex-work\culture-ancestry-tests"
if not exist "%ANCESTRY_OUT%" mkdir "%ANCESTRY_OUT%"
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%ANCESTRY_OUT%\\" /Fe:"%ANCESTRY_OUT%\mesh.exe" Tools\NativeTests\CultureAncestryTests.cpp PrimitiveMeshFactory.cpp
if errorlevel 1 exit /b %errorlevel%
"%ANCESTRY_OUT%\mesh.exe"
exit /b %errorlevel%

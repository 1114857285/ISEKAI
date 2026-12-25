@echo off
setlocal
cd /d "%~dp0\..\.."
set "CULTURE_VS=%~1"
if not defined CULTURE_VS set "CULTURE_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%CULTURE_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "CULTURE_OUT=.codex-work\culture-character-meshes"
if not exist "%CULTURE_OUT%" mkdir "%CULTURE_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /DNOMINMAX /Fo:"%CULTURE_OUT%\\" /Fe:"%CULTURE_OUT%\meshes.exe" Tools\NativeTests\CultureCharacterMeshTests.cpp PrimitiveMeshFactory.cpp
if errorlevel 1 exit /b %errorlevel%
"%CULTURE_OUT%\meshes.exe"
exit /b %errorlevel%

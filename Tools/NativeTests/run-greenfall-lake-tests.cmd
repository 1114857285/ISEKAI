@echo off
setlocal
cd /d "%~dp0\..\.."
rem Pure wave/contact tests; no game executable, SDK or visible-world claim.
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\greenfall-lake-native" mkdir ".codex-work\greenfall-lake-native"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /Fo.codex-work/greenfall-lake-native/GreenfallLakeWaveTests.obj /Fe.codex-work/greenfall-lake-native/greenfall-lake-tests.exe Tools\NativeTests\GreenfallLakeWaveTests.cpp
if errorlevel 1 exit /b %errorlevel%
.codex-work\greenfall-lake-native\greenfall-lake-tests.exe
exit /b %errorlevel%

@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
set "RIFT_PROJECT_TEMP="
for /f "usebackq delims=" %%i in (`powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ". .\Tools\IsekaiProjectTemp.ps1; Get-IsekaiProjectTemp -ProjectRoot (Get-Location).Path -Kind test"`) do set "RIFT_PROJECT_TEMP=%%i"
if not defined RIFT_PROJECT_TEMP exit /b 1
if /I not "%RIFT_PROJECT_TEMP:~0,3%"=="D:\" exit /b 1
set "TEMP=%RIFT_PROJECT_TEMP%"
set "TMP=%RIFT_PROJECT_TEMP%"
set "TMPDIR=%RIFT_PROJECT_TEMP%"
call "D:\Program Files\Microsoft Visual Studio\2026\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1
set "RIFT_CASES=FractureVolumeTests FractureTopologyTests RigidSurfaceCutTests"
set "RIFT_TEST_RUN=%RIFT_PROJECT_TEMP%\FractureMath-%RANDOM%-%RANDOM%"
mkdir "%RIFT_TEST_RUN%" || exit /b 1
set "RIFT_RESULT=1"
for %%i in (%RIFT_CASES%) do (
    cl /nologo /O2 /std:c++17 /EHsc /utf-8 /DNOMINMAX /I. /Fo"%RIFT_TEST_RUN%\%%i.obj" /Fe"%RIFT_TEST_RUN%\%%i.exe" Tools\NativeTests\%%i.cpp
    if errorlevel 1 goto cleanup
    "%RIFT_TEST_RUN%\%%i.exe"
    if errorlevel 1 goto cleanup
)
set "RIFT_RESULT=0"
:cleanup
for %%i in (%RIFT_CASES%) do (
    if exist "%RIFT_TEST_RUN%\%%i.obj" del "%RIFT_TEST_RUN%\%%i.obj"
    if exist "%RIFT_TEST_RUN%\%%i.exe" del "%RIFT_TEST_RUN%\%%i.exe"
)
rmdir "%RIFT_TEST_RUN%" || exit /b 1
exit /b %RIFT_RESULT%

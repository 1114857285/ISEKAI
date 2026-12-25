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
set "PLAN_DIR=%RIFT_PROJECT_TEMP%\CrownPlan-%RANDOM%-%RANDOM%"
mkdir "%PLAN_DIR%" || exit /b 1
cl /nologo /O2 /std:c++17 /EHsc /utf-8 /DNOMINMAX /I. /Fo"%PLAN_DIR%\\" /Fe"%PLAN_DIR%\CrownTests.exe" Tools\NativeTests\CrownPlanTests.cpp CrownPlan.cpp CrownDwelling.cpp CrownMatter.cpp
if errorlevel 1 exit /b 1
"%PLAN_DIR%\CrownTests.exe"
set "PLAN_RESULT=%ERRORLEVEL%"
for %%i in (CrownPlanTests.obj CrownPlan.obj CrownDwelling.obj CrownMatter.obj CrownTests.exe) do if exist "%PLAN_DIR%\%%i" del "%PLAN_DIR%\%%i"
rmdir "%PLAN_DIR%" || exit /b 1
exit /b %PLAN_RESULT%

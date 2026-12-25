@echo off
setlocal
cd /d "%~dp0\..\.."
rem Pure game-owned economic rules: no SDK, Scene, graphics or runtime world.
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
if not exist "%VSROOT%\Common7\Tools\VsDevCmd.bat" (
    echo Living market tests: Visual Studio tools not found. Pass the install root as argument 1.
    exit /b 2
)
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\living-market-native" mkdir ".codex-work\living-market-native"
if errorlevel 1 exit /b %errorlevel%
rem Tests use explicit failing checks, not assert or a shipping NDEBUG setting.
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /DNOMINMAX /Fo.codex-work/living-market-native/LivingMarketEconomyTests.obj /Fe.codex-work/living-market-native/living-market-tests.exe Tools\NativeTests\LivingMarketEconomyTests.cpp
if errorlevel 1 exit /b %errorlevel%
.codex-work\living-market-native\living-market-tests.exe
exit /b %errorlevel%

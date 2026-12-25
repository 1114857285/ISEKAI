@echo off
setlocal
cd /d "%~dp0\..\.."
set "SWORD_CARRY_VS=%~1"
if not defined SWORD_CARRY_VS set "SWORD_CARRY_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%SWORD_CARRY_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
for /f "delims=" %%I in ('node -p "require('node:crypto').randomUUID()"') do set "SWORD_CARRY_ID=%%I"
if not defined SWORD_CARRY_ID exit /b 1
set "SWORD_CARRY_OUT=.codex-work\wayfarer-sword-carry-test-%SWORD_CARRY_ID%"
if exist "%SWORD_CARRY_OUT%" exit /b 1
mkdir "%SWORD_CARRY_OUT%" || exit /b 1
pushd "%SWORD_CARRY_OUT%" || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /WX /Fe:wayfarer-sword-carry.exe ..\..\Tools\NativeTests\WayfarerSwordMotionHandoffTests.cpp || exit /b 1
wayfarer-sword-carry.exe || exit /b 1
popd

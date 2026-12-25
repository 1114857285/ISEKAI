@echo off
setlocal
cd /d "%~dp0\..\.."
set "PAIR_SEQUENCE_VS=%~1"
if not defined PAIR_SEQUENCE_VS set "PAIR_SEQUENCE_VS=D:\Program Files\Microsoft Visual Studio\2026"
call "%PAIR_SEQUENCE_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
for /f "delims=" %%I in ('node -p "require('node:crypto').randomUUID()"') do set "PAIR_SEQUENCE_ID=%%I"
if not defined PAIR_SEQUENCE_ID exit /b 1
set "PAIR_SEQUENCE_OUT=.codex-work\paired-sequence-%PAIR_SEQUENCE_ID%"
mkdir "%PAIR_SEQUENCE_OUT%" || exit /b 1
pushd "%PAIR_SEQUENCE_OUT%" || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /W4 /WX /Fe:paired.exe ..\..\Tools\NativeTests\InWorldPairedSequenceTests.cpp || exit /b 1
paired.exe || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /W4 /WX /Fe:followup.exe ..\..\Tools\NativeTests\CompanionFollowupTests.cpp || exit /b 1
followup.exe || exit /b 1
popd
echo Paired sequence binding and existing followup contracts passed.

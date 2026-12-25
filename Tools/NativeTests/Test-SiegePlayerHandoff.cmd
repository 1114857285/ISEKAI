@echo off
setlocal
cd /d "%~dp0..\.."
set "SIEGE_HANDOFF_VSROOT=%~1"
if not defined SIEGE_HANDOFF_VSROOT set "SIEGE_HANDOFF_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_HANDOFF_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
set "SIEGE_HANDOFF_OUT=.codex-work\siege-player-handoff"
if not exist "%SIEGE_HANDOFF_OUT%" mkdir "%SIEGE_HANDOFF_OUT%"
if errorlevel 1 exit /b 1
for %%T in (IsekaiCastleBattleRulesTests IsekaiCastleVisitReleaseTests IsekaiCastleWallSupplyTests IsekaiCastleCounterpushRecallTests IsekaiCastleLadderTests IsekaiCastleWallArcherSidearmTests) do (
    cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%SIEGE_HANDOFF_OUT%\%%T.obj" /Fe:"%SIEGE_HANDOFF_OUT%\%%T.exe" Tools\NativeTests\%%T.cpp
    if errorlevel 1 exit /b 1
    "%SIEGE_HANDOFF_OUT%\%%T.exe"
    if errorlevel 1 exit /b 1
)

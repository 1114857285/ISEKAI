@echo off
setlocal
cd /d "%~dp0..\.."
set "SIEGE_HOST_VSROOT=%~1"
if not defined SIEGE_HOST_VSROOT set "SIEGE_HOST_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%SIEGE_HOST_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "$lock = [xml](Get-Content -Raw -LiteralPath 'ThirdParty/AiNativeSdk/AiNativeSdk.version.props'); $lock.Project.PropertyGroup.AiNativeSdkVersion"`) do set "SIEGE_HOST_SDK_VERSION=%%V"
if not defined SIEGE_HOST_SDK_VERSION exit /b 1
set "SIEGE_HOST_SDK_INCLUDE=ThirdParty\AiNativeSdk\packages\%SIEGE_HOST_SDK_VERSION%\include"
if not exist "%SIEGE_HOST_SDK_INCLUDE%\AiNativeFixtureLighting.h" exit /b 1
for %%H in (
    IsekaiCastleBattleRoster.h IsekaiCastleBattleWorks.h IsekaiCastleBattlefield.h
    IsekaiCastleBreach.h IsekaiCastleCounterworks.h IsekaiCastleFrontline.h
    IsekaiCastleLadderDock.h IsekaiCastleLadderMotor.h IsekaiCastleSceneGeometry.h
    IsekaiCastleTerrain.h IsekaiHighridgeWallSupplyRoute.h IsekaiHighridgeWatchPosts.h
    IsekaiSiegeTestMaps.h IsekaiSiegeTestMapScene.h IsekaiSiegeTestSelection.h
) do (
    echo Checking %%H
    cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /Zs /DNDEBUG /D_WINDOWS /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I. /I"%SIEGE_HOST_SDK_INCLUDE%" /DISEKAI_SIEGE_HEADER=\"%%H\" Tools\NativeTests\IsekaiSiegeHostHeaderProbe.cpp
    if errorlevel 1 exit /b 1
)
echo Siege host headers: all syntax checks passed.

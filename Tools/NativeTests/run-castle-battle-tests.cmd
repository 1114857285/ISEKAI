@echo off
setlocal
cd /d "%~dp0\..\.."
set "CASTLE_TEST_VS=%~1"
if not defined CASTLE_TEST_VS set "CASTLE_TEST_VS=D:\Program Files\Microsoft Visual Studio\2026"
set "CASTLE_TEST_DIAGRAM=%~f2"
call "%CASTLE_TEST_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
for /f "delims=" %%P in ('node -p "require('./ThirdParty/AiNativeSdk/ainative-sdk.lock.json').packagePath"') do set "CASTLE_TEST_SDK=%%P"
if not defined CASTLE_TEST_SDK exit /b 2
for %%P in ("%CASTLE_TEST_SDK%\include") do set "CASTLE_TEST_SDK_INCLUDE=%%~fP"
if not exist "%CASTLE_TEST_SDK_INCLUDE%\AiNativeFixtureLighting.h" exit /b 2
rem A compiler failure must never fall through to an executable from an older run.
set "CASTLE_TEST_RUN="
for /f "delims=" %%P in ('node -p "require('node:crypto').randomUUID()"') do set "CASTLE_TEST_RUN=%%P"
if not defined CASTLE_TEST_RUN exit /b 1
set "CASTLE_TEST_OUT=.codex-work\castle-battle-tests-%CASTLE_TEST_RUN%"
if exist "%CASTLE_TEST_OUT%" exit /b 1
mkdir "%CASTLE_TEST_OUT%"
if errorlevel 1 exit /b 1
pushd "%CASTLE_TEST_OUT%"
if errorlevel 1 exit /b 1
echo Castle suite fresh output: %CASTLE_TEST_OUT%
rem Use the same C++ template lookup and Windows macro policy as Release x64.
set "CASTLE_TEST_CXX=/nologo /std:c++17 /permissive- /Zc:__cplusplus /utf-8 /EHsc /DNOMINMAX"
rem Compile-time contact batching contract; never start an engine scenario.
cl %CASTLE_TEST_CXX% /Zs /W4 /WX ..\..\Tools\NativeTests\CharacterDrivenContactBatchContract.cpp
if errorlevel 1 exit /b 1
for %%T in (IsekaiCastleBattleRulesTests CloudbreakSecondGroundApproachTests IsekaiCastleLadderTests IsekaiCastleMapLayoutTests IsekaiCastleRoomArchitectureTests FallbackSpatialQueryWorkTests IsekaiCastleAssaultFlowTests IsekaiCastleWorksFeedbackTests IsekaiCastleSiegeAimTests IsekaiCastleDeckContactTests IsekaiCastleBowCoverTests IsekaiCastleWallArcherSidearmTests IsekaiCastleWallSupplyTests IsekaiCastleWorkApproachTests IsekaiCastleFieldCoverTests IsekaiCastleWorkMarchTests GameplayEventDomainTests) do (
  cl %CASTLE_TEST_CXX% /O2 /W4 /WX /I"%CASTLE_TEST_SDK_INCLUDE%" /Fe:%%T.exe ..\..\Tools\NativeTests\%%T.cpp
  if errorlevel 1 exit /b 1
  if not exist "%%T.exe" exit /b 1
  if "%%T"=="IsekaiCastleMapLayoutTests" (
    if defined CASTLE_TEST_DIAGRAM (
      %%T.exe "%CASTLE_TEST_DIAGRAM%"
    ) else (
      %%T.exe
    )
  ) else (
    %%T.exe
  )
  if errorlevel 1 exit /b 1
)
cl %CASTLE_TEST_CXX% /O2 /W4 /WX /Fe:CloudbreakSurfaceMarkTests.exe ..\..\Tools\NativeTests\CloudbreakSurfaceMarkTests.cpp ..\..\SurfaceMarkSystem.cpp
if errorlevel 1 exit /b 1
if not exist "CloudbreakSurfaceMarkTests.exe" exit /b 1
CloudbreakSurfaceMarkTests.exe
if errorlevel 1 exit /b 1
rem Link the CPU VFX module and its real asset dependencies, but run no host or loader.
rem Match Release x64 definitions and warning level for existing production sources only.
cl %CASTLE_TEST_CXX% /O2 /W3 /WX /DNDEBUG /D_WINDOWS /D_CRT_SECURE_NO_WARNINGS /c ..\..\EffectsSystem.cpp ..\..\VfxGraphAsset.cpp ..\..\CgltfLoader.cpp
if errorlevel 1 exit /b 1
for %%O in (EffectsSystem VfxGraphAsset CgltfLoader) do if not exist "%%O.obj" exit /b 1
cl %CASTLE_TEST_CXX% /O2 /W4 /WX /Fe:CombatVfxVisitTests.exe ..\..\Tools\NativeTests\CombatVfxVisitTests.cpp ..\..\RuntimeEnvironment.cpp EffectsSystem.obj VfxGraphAsset.obj CgltfLoader.obj
if errorlevel 1 exit /b 1
if not exist "CombatVfxVisitTests.exe" exit /b 1
CombatVfxVisitTests.exe
if errorlevel 1 exit /b 1
echo CASTLE_SUITE_ALL_FRESH_PASS=%CASTLE_TEST_RUN%
popd
exit /b 0

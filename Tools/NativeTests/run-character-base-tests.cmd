@echo off
setlocal
cd /d "%~dp0\..\.."
set "CB_VS=%~1"
if not defined CB_VS set "CB_VS=D:\Program Files\Microsoft Visual Studio\2026"
if not exist "%CB_VS%\Common7\Tools\VsDevCmd.bat" exit /b 2
call "%CB_VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "CB_SDK="
for /f "usebackq delims=" %%v in (`powershell -NoProfile -Command "([xml](Get-Content -Raw ThirdParty/AiNativeSdk/AiNativeSdk.version.props)).Project.PropertyGroup.AiNativeSdkVersion"`) do set "CB_SDK=ThirdParty\AiNativeSdk\packages\%%v\include"
if not exist "%CB_SDK%\AiDataChangeJournal.h" exit /b 2
set "CB_RUN="
for /f "usebackq delims=" %%r in (`powershell -NoProfile -Command "[guid]::NewGuid().ToString('N')"`) do set "CB_RUN=%%r"
if not defined CB_RUN exit /b 2
set "CB_OUT=.codex-work\character-base\%CB_RUN%"
mkdir "%CB_OUT%"
if errorlevel 1 exit /b %errorlevel%
echo Building CharacterBase data tests from current sources in %CB_OUT%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /I"%CB_SDK%" /I. /Fo"%CB_OUT%/definition.obj" /Fe"%CB_OUT%/definition.exe" Tests\CharacterCombatDefinitionTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%CB_OUT%\definition.exe"
if errorlevel 1 exit /b %errorlevel%
rem MSVC resolves the monolithic EcsWorld translation unit and its transitive
rem references before dead stripping. Link their real implementations, never
rem mock EcsWorld or use possibly stale objects from a previous game build.
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /MP4 /Gy /Gw /Zc:inline /DNDEBUG /DNOMINMAX /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I"%CB_SDK%" /I. /Fo"%CB_OUT%/" /Fe"%CB_OUT%/tests.exe" ^
 Tests\CharacterBaseTests.cpp CharacterBase.cpp EcsWorld.cpp EcsSystems.cpp PhysicsWorld.cpp KinematicFallbackPhysicsBackend.cpp JoltPhysicsBackend.cpp ^
 DebugDrawSystem.cpp DebugRuntimeSettings.cpp RuntimeEnvironment.cpp RenderScene.cpp BattlefieldTargetCandidateCache.cpp IsekaiSandboxRuntime.cpp LivingWorldRuntime.cpp ^
 AiBridgeSystem.cpp AiRequestLifecycleController.cpp AiRequestLifecycleRegistry.cpp AiRequestEvidenceRefs.cpp /link /OPT:REF
if errorlevel 1 exit /b %errorlevel%
rem Pin the ordinary corpse cleanup policy for the field/reserve positive control.
set "DX12_DEAD_ACTOR_AUTO_HIDE=1"
set "DX12_DEAD_ACTOR_HIDE_DELAY=0.45"
"%CB_OUT%\tests.exe"
if errorlevel 1 exit /b %errorlevel%
rem Keep failures for diagnosis; successful runs remove only their private work directory.
powershell -NoProfile -Command "$base=(Resolve-Path -LiteralPath '.codex-work\character-base').Path; $p=Get-Item -LiteralPath $env:CB_OUT -ErrorAction Stop; if ($p.Parent.FullName -ne $base -or $p.Name -notmatch '^[a-f0-9]{32}$') {exit 2}; Remove-Item -LiteralPath $p.FullName -Force -Recurse -ErrorAction Stop"
exit /b %errorlevel%

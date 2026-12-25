@echo off
setlocal
cd /d "%~dp0\..\.."
rem Actual consumer data-only CPU linkage, no game, scene or physics simulation.
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
if not exist "%VSROOT%\Common7\Tools\VsDevCmd.bat" exit /b 2
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
rem Read the installed immutable package identity rather than an obsolete test pin.
for /f "delims=" %%P in ('node -p "require('./ThirdParty/AiNativeSdk/ainative-sdk.lock.json').packagePath"') do set "SDK=%%P"
if not defined SDK exit /b 2
for /f "delims=" %%V in ('node -p "require('./ThirdParty/AiNativeSdk/ainative-sdk.lock.json').version"') do set "SDK_VERSION=%%V"
if not defined SDK_VERSION exit /b 2
if not exist "%SDK%\include\AiDataChangeJournal.h" exit /b 2
if not exist "%SDK%\include\AiDataTextEvidence.h" exit /b 2
if not exist "%SDK%\include\AiLifecycleDataCapture.h" exit /b 2
if not exist "%SDK%\include\AiNativeEditorProperty.h" exit /b 2
if not exist "%SDK%\include\AiNativeMaterialTransaction.h" exit /b 2
if not exist ".codex-work\material210-native-cpu" mkdir ".codex-work\material210-native-cpu"
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /Gy /Zc:inline /DNOMINMAX /DNDEBUG /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /showIncludes /I"%SDK%\include" /I. /Fo".codex-work/material210-native-cpu/" /Fe".codex-work/material210-native-cpu/native-data-tests.exe" Tools\NativeTests\AiNativeDataBindingTests.cpp EcsWorld.cpp AiRuntimeHost.cpp AiBridgeSystem.cpp AiRequestLifecycleRegistry.cpp AiRequestLifecycleController.cpp AiRequestEvidenceRefs.cpp AiDomainMaturityRegistry.cpp AiVfxContextBuilder.cpp VfxGraphAsset.cpp PhysicsWorld.cpp JoltPhysicsBackend.cpp KinematicFallbackPhysicsBackend.cpp EcsSystems.cpp DebugDrawSystem.cpp DebugRuntimeSettings.cpp RuntimeEnvironment.cpp RenderScene.cpp BattlefieldTargetCandidateCache.cpp IsekaiSandboxRuntime.cpp LivingWorldRuntime.cpp IsekaiAiNativeProjectAdapter.cpp "%SDK%\src\AiNativeProjectAdapterContract.cpp" "%SDK%\src\AiNativeStableProfile.cpp" "%SDK%\src\AiLevelSpatialAuthoringKernel.cpp" /link /OPT:REF
if errorlevel 1 exit /b %errorlevel%
.codex-work\material210-native-cpu\native-data-tests.exe "%SDK_VERSION%"
exit /b %errorlevel%

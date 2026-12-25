@echo off
setlocal
cd /d "%~dp0\..\.."
rem CPU source validation only. Does not install SDK, compile Scene or launch game.
set "PUBLISHER=%~1"
if not defined PUBLISHER set "PUBLISHER=D:\HAL\DX22\dx11pbr\Direct3D12PBRRenderingC"
set "LEGACY=ThirdParty\AiNativeSdk\packages\0.10.220"
set "FIXTURE=%PUBLISHER%\AiNative\Docs\40_logs\assets\village_composition_execution_20261003\construction.plan.json"
if not exist "%PUBLISHER%\AiConstructionPlanKernel.cpp" exit /b 2
if not exist "%LEGACY%\include\AiConstructionPlanKernel.h" exit /b 2
if not exist "%FIXTURE%" exit /b 2
call "D:\Program Files\Microsoft Visual Studio\2026\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\construction-binding" mkdir ".codex-work\construction-binding"
if not exist ".codex-work\construction-binding\new" mkdir ".codex-work\construction-binding\new"
if not exist ".codex-work\construction-binding\legacy" mkdir ".codex-work\construction-binding\legacy"
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /I"%PUBLISHER%" /I. /Fo.codex-work/construction-binding/new/ /Fe.codex-work/construction-binding/new/binding-tests.exe Tools/NativeTests/IsekaiAiNativeConstructionBindingTests.cpp "%PUBLISHER%/AiConstructionPlanKernel.cpp" >.codex-work/construction-binding/new/compile.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\construction-binding\new\compile.log"
if not "%RESULT%"=="0" exit /b %RESULT%
".codex-work\construction-binding\new\binding-tests.exe" "%FIXTURE%" >.codex-work/construction-binding/new/run.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\construction-binding\new\run.log"
if not "%RESULT%"=="0" exit /b %RESULT%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W4 /DISEKAI_CONSTRUCTION_EXPECT_LEGACY /I"%LEGACY%/include" /I. /Fo.codex-work/construction-binding/legacy/ /Fe.codex-work/construction-binding/legacy/binding-tests.exe Tools/NativeTests/IsekaiAiNativeConstructionBindingTests.cpp "%LEGACY%/src/AiConstructionPlanKernel.cpp" >.codex-work/construction-binding/legacy/compile.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\construction-binding\legacy\compile.log"
if not "%RESULT%"=="0" exit /b %RESULT%
".codex-work\construction-binding\legacy\binding-tests.exe" "%FIXTURE%" >.codex-work/construction-binding/legacy/run.log 2>&1
set "RESULT=%errorlevel%"
type ".codex-work\construction-binding\legacy\run.log"
exit /b %RESULT%

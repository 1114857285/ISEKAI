@echo off
setlocal
cd /d "%~dp0\..\.."
if "%~1"=="" exit /b 2
set "PUBLISHER=%~1"
if not exist "%PUBLISHER%\AiNativeEditorProperty.h" exit /b 2
call "D:\Program Files\Microsoft Visual Studio\2026\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist ".codex-work\glb-tint222" mkdir ".codex-work\glb-tint222"
rem Compile only. New publisher headers first; never overwrite a frozen SDK.
set "EXTRA_INCLUDE="
set "OUTPUT=native-integration"
if not "%~2"=="" (
  if not exist "%~2\AiNativeEditorProperty.h" exit /b 2
  set EXTRA_INCLUDE=/DGLB_TINT_EXPECT_LEGACY /I"%~2"
  set "OUTPUT=legacy-integration"
)
cl /nologo /c /std:c++17 /utf-8 /EHsc /O2 /MD /W3 /bigobj /DNDEBUG /D_WINDOWS /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DUNICODE /D_UNICODE %EXTRA_INCLUDE% /I"%PUBLISHER%" /I. /IThirdParty\JoltPhysics /Fo".codex-work/glb-tint222/%OUTPUT%.obj" Tools\NativeTests\IsekaiAiNativeMeshTintIntegration.cpp
exit /b %errorlevel%

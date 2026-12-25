@echo off
setlocal
cd /d "%~dp0..\.."
set "HIGHRIDGE_VSROOT=%~1"
if not defined HIGHRIDGE_VSROOT set "HIGHRIDGE_VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%HIGHRIDGE_VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "HIGHRIDGE_PERIMETER_OUT=.codex-work\highridge-perimeter"
if not exist "%HIGHRIDGE_PERIMETER_OUT%" mkdir "%HIGHRIDGE_PERIMETER_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\perimeter.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\perimeter.exe" Tools\NativeTests\IsekaiHighridgePerimeterTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\perimeter.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\bastion-route.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\bastion-route.exe" Tools\NativeTests\IsekaiHighridgeBastionRouteTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\bastion-route.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\ward.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\ward.exe" Tools\NativeTests\IsekaiSiegeHighridgeWardRouteTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\ward.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\legacy-rooms.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\legacy-rooms.exe" Tools\NativeTests\IsekaiHighridgeLegacyRoomsTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\legacy-rooms.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\gate-dispersal.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\gate-dispersal.exe" Tools\NativeTests\IsekaiHighridgeGateDispersalTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\gate-dispersal.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /O2 /W4 /WX /Fo:"%HIGHRIDGE_PERIMETER_OUT%\split-ward.obj" /Fe:"%HIGHRIDGE_PERIMETER_OUT%\split-ward.exe" Tools\NativeTests\IsekaiHighridgeSideAssaultTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%HIGHRIDGE_PERIMETER_OUT%\split-ward.exe"
exit /b %errorlevel%

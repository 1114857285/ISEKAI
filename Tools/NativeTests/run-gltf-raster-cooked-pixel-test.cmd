@echo off
setlocal
if "%~1"=="" exit /b 2
set "GLTF_RASTER_TEST_OUT=%~f1"
if exist "%GLTF_RASTER_TEST_OUT%" exit /b 2
set "GLTF_RASTER_TEST_VS=%~2"
if not defined GLTF_RASTER_TEST_VS set "GLTF_RASTER_TEST_VS=D:\Program Files\Microsoft Visual Studio\2026"
cd /d "%~dp0\..\.."
set "GLTF_RASTER_PROJECT=%CD%"
if not exist "%GLTF_RASTER_PROJECT%\x64\Release\gltf_pbr_ps.cso" exit /b 2
if not exist "%GLTF_RASTER_PROJECT%\x64\Release\primitive_ps.cso" exit /b 2
call "%GLTF_RASTER_TEST_VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
mkdir "%GLTF_RASTER_TEST_OUT%"
if errorlevel 1 exit /b 1
pushd "%GLTF_RASTER_TEST_OUT%"
cl /nologo /std:c++17 /Zc:__cplusplus /utf-8 /EHsc /W4 /WX /DNOMINMAX /Fe:GltfRasterCookedPixelTests.exe "%GLTF_RASTER_PROJECT%\Tools\NativeTests\GltfRasterCookedPixelTests.cpp" d3dcompiler.lib
if errorlevel 1 (popd & exit /b 1)
GltfRasterCookedPixelTests.exe "%GLTF_RASTER_PROJECT%" "%GLTF_RASTER_PROJECT%\x64\Release\gltf_pbr_ps.cso" "%GLTF_RASTER_TEST_OUT%"
if errorlevel 1 (popd & exit /b 1)
mkdir "%GLTF_RASTER_TEST_OUT%\primitive"
if errorlevel 1 (popd & exit /b 1)
GltfRasterCookedPixelTests.exe "%GLTF_RASTER_PROJECT%" "%GLTF_RASTER_PROJECT%\x64\Release\primitive_ps.cso" "%GLTF_RASTER_TEST_OUT%\primitive" primitive
if errorlevel 1 (popd & exit /b 1)
popd
exit /b 0

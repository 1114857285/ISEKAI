@echo off
setlocal
cd /d "%~dp0\..\.."
set "VSROOT=%~1"
if not defined VSROOT set "VSROOT=D:\Program Files\Microsoft Visual Studio\2026"
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
set "RIG_OUT=.codex-work\cuberig-sampling"
if not exist "%RIG_OUT%" mkdir "%RIG_OUT%"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\sampling.obj" /Fe"%RIG_OUT%\sampling.exe" Tests\CubeRigClipSamplingTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\sampling.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\state-machine.obj" /Fe"%RIG_OUT%\state-machine.exe" Tests\CharacterAnimationStateMachineTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\state-machine.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\foot-plant.obj" /Fe"%RIG_OUT%\foot-plant.exe" Tests\CubeRigFootPlantTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\foot-plant.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\support-grip.obj" /Fe"%RIG_OUT%\support-grip.exe" Tools\NativeTests\CubeRigSupportGripTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\support-grip.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\ready-grip.obj" /Fe"%RIG_OUT%\ready-grip.exe" Tests\CubeRigReadyGripTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\ready-grip.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\waist-connection.obj" /Fe"%RIG_OUT%\waist-connection.exe" Tests\CubeRigWaistConnectionTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\waist-connection.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\humanoid-bind.obj" /Fe"%RIG_OUT%\humanoid-bind.exe" Tests\CubeMeshHumanoidBindTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\humanoid-bind.exe"
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\humanoid-bind.exe" Res\Gameplay\CubeRig\Library\Clips
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\digit-skin.obj" /Fe"%RIG_OUT%\digit-skin.exe" Tests\CubeMeshDigitSkinTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\digit-skin.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\profession-contact.obj" /Fe"%RIG_OUT%\profession-contact.exe" Tests\CubeRigProfessionContactTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\profession-contact.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /c /Fo"%RIG_OUT%\join-mesh.obj" PrimitiveMeshFactory.cpp
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\equipment-join.obj" /Fe"%RIG_OUT%\equipment-join.exe" Tests\CubeMeshEquipmentJoinTests.cpp "%RIG_OUT%\join-mesh.obj"
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\equipment-join.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\directional.obj" /Fe"%RIG_OUT%\directional.exe" Tests\CubeRigDirectionalMotionTests.cpp
if errorlevel 1 exit /b %errorlevel%
"%RIG_OUT%\directional.exe"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"%RIG_OUT%\spans.obj" /Fe"%RIG_OUT%\spans.exe" Tools\NativeTests\CubeMeshRigidSpanTests.cpp
if errorlevel 1 exit /b %errorlevel%
powershell -NoProfile -Command "$clips = [IO.Directory]::GetFiles('Res/Gameplay/CubeRig/Clips','*.cuberigclip','AllDirectories'); if (!$clips.Count) {exit 2}; & '.codex-work/cuberig-sampling/spans.exe' @clips; exit $LASTEXITCODE"
exit /b %errorlevel%

@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Test build: compiles the newest local code into x64\Test (the accepted
rem Release in x64\Release is never touched) and starts Crown City with
rem DX12_TEST_BUILD=1, which turns on features that are still under test.
rem Not stable by design. Usage: Play-Test.cmd [lab] [battle] [nobuild] [record] [pure] [elements^|show^|ball^|boat^|slowdike^|days^|land [new]] [gpu^|gpu60^|jolt]
rem record: write every physics call to .codex-work\physics\recordings for replay.
rem pure: only the depth field and the 3-D particles, no stand-in spray or crests.
rem elements: lab 12, on foot, the eight elements in hand (1-8, hold left button, X).
rem show [n]: films that play by themselves, all of them or only the n-th (X takes over).
rem ball, boat: a ball that dips and a boat that sails, in lab 8. slowdike: lab 11, a slow breach.
rem days: two houses are blown up, then night after night: what the people say
rem and mend is worked out by the local 4B model. In the city, N does it any time.
rem land: a small holding of your own on the continent. Write anything on its notice
rem board (E): the people read it and live by it. N held: time runs. J: the world log.
rem At the entrance, looking out: E goes away for some days. It is kept when the game is
rem closed and goes on from there; land new: begin again.
rem There P unrolls a parchment: draw walls with the left button, write what it is, Enter.
rem gpu: default 120 Hz GPU solver. jolt: CPU reference for comparisons.
rem gpu60: the same at 60 Hz (one GPU step of 1/60 s per physics call).
rem In giant form (test build), K blows up a quarter of the city at once and
rem three seconds later puts it under eight metres of water: the stress test.
rem In game, F9 cycles Jolt / GPU 1/120 / GPU 1/60 and restarts the round.
set "ISEKAI_ROOT=%~dp0"
set "TEST_BATTLE="
set "TEST_NOBUILD="
set "TEST_RECORD="
set "TEST_LAB="
set "DX12_CROWN_SHOW="
set "DX12_CROWN_PURE_WATER="
set "DX12_CROWN_DIP="
set "DX12_CROWN_LAB_SLOW_DIKE="
set "DX12_CROWN_BENCH_DAYS="
set "DX12_CROWN_BENCH_DAYS_POST="
set "DX12_CROWN_FRONTIER="
set "DX12_CROWN_HOLDING_NEW="
set "TEST_GPU="
:args
if "%~1"=="" goto run
if /i "%~1"=="lab" (set "TEST_LAB=-Lab 1" & shift & goto args)
if defined DX12_CROWN_SHOW for %%N in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28) do if "%~1"=="%%N" (set "DX12_CROWN_SHOW=%%N" & shift & goto args)
if defined TEST_LAB for %%N in (1 2 3 4 5 6 7 8 9 10 11 12) do if "%~1"=="%%N" (set "TEST_LAB=-Lab %%N" & shift & goto args)
if /i "%~1"=="battle" (set "TEST_BATTLE=-Battle" & shift & goto args)
if /i "%~1"=="nobuild" (set "TEST_NOBUILD=1" & shift & goto args)
if /i "%~1"=="record" (set "TEST_RECORD=-Record" & shift & goto args)
if /i "%~1"=="pure" (set "DX12_CROWN_PURE_WATER=1" & shift & goto args)
if /i "%~1"=="elements" (set "TEST_LAB=-Lab 12" & shift & goto args)
if /i "%~1"=="show" (set "TEST_LAB=-Lab 12" & set "DX12_CROWN_SHOW=99" & shift & goto args)
if /i "%~1"=="ball" (set "TEST_LAB=-Lab 8" & set "DX12_CROWN_DIP=1" & shift & goto args)
if /i "%~1"=="boat" (set "TEST_LAB=-Lab 8" & set "DX12_CROWN_DIP=2" & shift & goto args)
if /i "%~1"=="slowdike" (set "TEST_LAB=-Lab 11" & set "DX12_CROWN_LAB_SLOW_DIKE=1" & shift & goto args)
if /i "%~1"=="days" (set "DX12_CROWN_BENCH_DAYS=6" & shift & goto args)
if /i "%~1"=="land" (set "DX12_CROWN_FRONTIER=1" & shift & goto args)
if /i "%~1"=="new" (set "DX12_CROWN_HOLDING_NEW=1" & shift & goto args)
if /i "%~1"=="jolt" (set "TEST_GPU=-JoltPhysics" & shift & goto args)
if /i "%~1"=="gpu" (set "TEST_GPU=-GpuPhysics" & shift & goto args)
if /i "%~1"=="gpu60" (set "TEST_GPU=-GpuPhysics -GpuWholeStep" & shift & goto args)
echo Usage: Play-Test.cmd [lab] [battle] [nobuild] [record] [pure] [elements^|show^|ball^|boat^|slowdike^|days^|land [new]] [gpu^|gpu60^|jolt]
exit /b 2
:run
pushd "%ISEKAI_ROOT%" >nul
if not defined TEST_NOBUILD (
    echo [ISEKAI TEST] Building the newest code into x64\Test ...
    powershell -NoProfile -ExecutionPolicy Bypass -File "%ISEKAI_ROOT%Tools\BuildShort.ps1" -Configuration Release -Platform x64 -OutputDirectory "%ISEKAI_ROOT%x64\Test"
    if errorlevel 1 (
        echo [ISEKAI TEST] Build failed. Log: "%ISEKAI_ROOT%x64\Test\msbuild_short.log"
        pause
        popd
        exit /b 1
    )
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%ISEKAI_ROOT%Tools\Start-CrownCity.ps1" -Test %TEST_BATTLE% %TEST_RECORD% %TEST_GPU% %TEST_LAB%
if errorlevel 1 (
    echo [ISEKAI TEST] The test build could not start.
    pause
    popd
    exit /b 1
)
popd
exit /b 0

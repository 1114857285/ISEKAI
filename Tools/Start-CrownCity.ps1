# -Test: start the test build (x64\Test, see Play-Test.cmd) with DX12_TEST_BUILD=1.
# -Record: with -Test, record every physics call to .codex-work\physics\recordings (AI_NAV_PHYSICS_RECORDER).
# Test builds default to the in-house GPU 120 Hz solver. -JoltPhysics selects the reference.
# -GpuWholeStep: with -GpuPhysics, one GPU solver step per physics call, as Jolt (the 60 Hz test, DX12_PHYSICS_GPU_WHOLE_STEP=1).
# -Bench <seconds>: the unattended scripted session (CrownGame.cpp AI_NAV_CROWN_BENCH); the game quits at the end.
# -CpuPalette: with -GpuPhysics, the CPU-built draw palette (DX12_FRACTURE_POSE_GATHER=0), for comparisons.
# -PoseCheck: with -GpuPhysics, compare the GPU-built draw palette with the CPU one every frame (DX12_FRACTURE_POSE_CHECK=1).
param([switch]$Battle, [switch]$Test, [switch]$Record, [switch]$GpuPhysics, [switch]$JoltPhysics, [switch]$GpuWholeStep, [int]$Bench = 0, [switch]$PoseCheck, [switch]$CpuPalette, [switch]$BenchSwitch, [switch]$BenchHeavy, [int]$PassTiming = 0, [switch]$KernelProfile, [switch]$BenchLook, [switch]$ShadowAB, [switch]$ShadowR2, [switch]$BenchFlood, [hashtable]$Env = @{}, [switch]$PassThru, [ValidateRange(0,12)][int]$Lab = 0)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'IsekaiLaunchEnvironment.ps1')
. (Join-Path $PSScriptRoot 'IsekaiProjectTemp.ps1')

$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$exe = Join-Path $root $(if ($Test) { 'x64\Test\ISEKAI.exe' } else { 'x64\Release\ISEKAI.exe' })
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Release executable missing: $exe" }
Assert-IsekaiLaunchAvailable -Executable $exe

# Only the new game process receives these settings. Keep the player's UI
# language but do not inherit a campaign path, capture session or automation.
$launch = [Diagnostics.ProcessStartInfo]::new($exe, '--crown-city')
$launch.WorkingDirectory = $root
$launch.UseShellExecute = $false
$child = $launch.EnvironmentVariables
foreach ($name in @($child.Keys)) {
    if ($name -like 'DX12_*' -and $name -ne 'DX12_GAME_UI_LANGUAGE') { $child.Remove($name) }
}
# What Play-Test.cmd asks for by name is not leftover automation.
if ($Test) {
    foreach ($name in 'DX12_CROWN_SHOW','DX12_CROWN_PURE_WATER','DX12_CROWN_DIP','DX12_CROWN_LAB_SLOW_DIKE','DX12_CROWN_BENCH_DAYS','DX12_CROWN_BENCH_DAYS_POST','DX12_CROWN_FRONTIER','DX12_CROWN_HOLDING','DX12_CROWN_HOLDING_NEW','DX12_REMOTE_MIND') {
        $value = [Environment]::GetEnvironmentVariable($name)
        if ($value) { $child[$name] = $value }
    }
}
$child['DX12_BORDERLESS_FULLSCREEN'] = '1'
if ($Battle) { $child['DX12_CROWN_BATTLE'] = '1' }
if ($Bench -gt 0) { $child['DX12_CROWN_BENCH'] = "$Bench" }
if ($BenchSwitch) { $child['DX12_CROWN_BENCH_SWITCH'] = '1' }   # F9 at 1/3 and 2/3 of the bench
if ($BenchHeavy) { $child['DX12_CROWN_BENCH_HEAVY'] = '1' }     # full-power bolts on one district
if ($BenchFlood) { $child['DX12_CROWN_BENCH_FLOOD'] = '1' }     # Q (flood) every 20 s, turning slowly
if ($BenchLook) { $child['DX12_CROWN_BENCH_LOOK'] = '1' }       # after 40% of the run, look around the ruin
if ($ShadowAB) { $child['DX12_CROWN_BENCH_SHADOW_AB'] = '1' }   # F11 every 12 s while looking
if ($ShadowR2) { $child['DX12_CROWN_SHADOW_R2'] = '1' }         # start with the R2 sun shadow cache (test build, F11)
# -PassTiming <stride>: per-pass GPU times every stride-th frame ([IsekaiGpuPassTiming] lines).
if ($PassTiming -gt 0) { $child['DX12_GPU_PASS_TIMING'] = '1'; $child['DX12_GPU_PASS_TIMING_STRIDE'] = "$PassTiming" }
if ($Test) { $child['DX12_TEST_BUILD'] = '1' }
if ($Lab) {
    if (!$Test -or $Battle) { throw 'Select the test build and a single physics lab station without battle.' }
    $child['DX12_CROWN_LAB'] = "$Lab"
}
foreach ($k in $Env.Keys) { $child[$k] = [string]$Env[$k] }   # -Env @{ NAME = 'value' }: any extra switches
if ($Test -and $GpuPhysics -and $JoltPhysics) { throw 'Select only one rigid body solver.' }
# PHYREC02 is a Jolt call log. Lab water/solids recordings are independent.
if ($Test -and $Record -and $GpuPhysics) { throw 'Use -Record with Jolt or use Run-CrownLab.ps1 for GPU traces.' }
if ($Test -and ($JoltPhysics -or $Record)) {
    $child['DX12_PHYSICS_GPU']='0'
    Write-Host '[ISEKAI TEST] Rubble physics: Jolt reference'
} elseif ($Test) {
    $child['DX12_PHYSICS_GPU'] = '1'
    Write-Host '[ISEKAI TEST] Rubble physics: GPU solver'
    if ($PoseCheck) { $child['DX12_FRACTURE_POSE_CHECK'] = '1' }
    if ($KernelProfile -and -not $child['DX12_PHYSICS_KERNEL_PROFILE']) { $child['DX12_PHYSICS_KERNEL_PROFILE'] = '1' }   # per-kernel GPU times in the log
    if ($CpuPalette) { $child['DX12_FRACTURE_POSE_GATHER'] = '0' }
    if ($GpuWholeStep) {
        $child['DX12_PHYSICS_GPU_WHOLE_STEP'] = '1'
        Write-Host '[ISEKAI TEST] GPU physics at 60 Hz (one step of 1/60 s per call)'
    }
}
if ($Test -and $Record) {
    $folder = Join-Path $root '.codex-work\physics\recordings'
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $file = Join-Path $folder ("crown-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + ".phyrec")
    $child['DX12_PHYSICS_RECORD'] = $file
    Write-Host "[ISEKAI TEST] Recording physics to $file"
}
$child['DX12_DISABLE_ISEKAI_SANDBOX'] = '1'
foreach ($name in 'DX12_ISEKAI_SESSION_SAVE','DX12_AI_RUNTIME','DX12_AI_BRIDGE',
    'DX12_AI_BRIDGE_COMMANDS','DX12_EFFECTS','DX12_IMGUI') {
    $child[$name] = '0'
}
if ($Test) {
    # The game's console output, for reading after the session (main.cpp DX12_STDOUT_FILE).
    $logs = Join-Path $root '.codex-work\logs'
    New-Item -ItemType Directory -Force -Path $logs | Out-Null
    $log = Join-Path $logs ('crown-test-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
    $child['DX12_STDOUT_FILE'] = $log
    Write-Host "[ISEKAI TEST] Log: $log"
}
$scratch = Get-IsekaiProjectTemp -ProjectRoot $root -Kind test
foreach ($name in 'TEMP','TMP','TMPDIR') { $child[$name] = $scratch }

$game = [Diagnostics.Process]::Start($launch)
if (!$game) { throw 'Crown City did not start.' }
if ($PassThru) {
    [pscustomobject]@{ Process = $game; Log = $log }
} else { $game.Dispose() }

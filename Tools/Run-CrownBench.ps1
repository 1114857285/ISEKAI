# AI_NAV_CROWN_BENCH
# Unattended in-game comparison: runs the scripted session (CrownGame.cpp
# AI_NAV_CROWN_BENCH) once per backend in the test build, waits for each to
# quit, then prints the frame-time breakdown (Analyze-CrownLog.ps1).
# The scripted test build advances independently of focus and captures
# its own back buffer. No desktop capture, focus changes or keyboard events.
# Backends: jolt, gpu, gpu60 (one step per call), gpucpu (gpu with the CPU-built draw palette).
param([ValidateSet('jolt', 'gpu', 'gpu60', 'gpucpu')][string[]]$Backend = @('jolt', 'gpu', 'gpu60'), [int]$Seconds = 75, [switch]$PoseCheck, [switch]$Heavy, [switch]$Battle, [switch]$Switch, [double[]]$Shots = @(), [int]$PassTiming = 0, [switch]$KernelProfile, [switch]$Look, [switch]$ShadowAB, [switch]$ShadowR2, [switch]$Flood, [hashtable]$Env = @{}, [switch]$PassThru)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$logs = @()
# Never touch a session someone is playing: refuse while any ISEKAI runs
# (a running game also locks x64\Test\ISEKAI.exe, so Play-Test.cmd cannot
# rebuild it, and this script would otherwise focus or wait on that game).
if (Get-Process ISEKAI -ErrorAction SilentlyContinue) { Write-Host "[bench] ISEKAI is already running (someone is playing); not starting."; exit 3 }
foreach ($b in $Backend) {
    if (Get-Process ISEKAI -ErrorAction SilentlyContinue) { throw 'ISEKAI.exe is already running; close it first.' }
    $flags = @{ Test = $true; Bench = $Seconds }
    if ($b -ne 'jolt') { $flags.GpuPhysics = $true } else { $flags.JoltPhysics = $true }
    if ($b -eq 'gpu60') { $flags.GpuWholeStep = $true }
    if ($PoseCheck -and $b -ne 'jolt') { $flags.PoseCheck = $true }
    if ($b -eq 'gpucpu') { $flags.CpuPalette = $true }
    if ($Heavy) { $flags.BenchHeavy = $true }
    if ($Battle) { $flags.Battle = $true }
    if ($Switch) { $flags.BenchSwitch = $true }
    if ($Look) { $flags.BenchLook = $true }
    if ($Flood) { $flags.BenchFlood = $true }
    if ($Env.Count) { $flags.Env = $Env.Clone() }
    if ($Shots.Count) {
        if ($Shots.Count -gt 12 -or ($Shots | Where-Object { $_ -lt 0 -or $_ -ge $Seconds } | Measure-Object).Count) {
            throw 'Choose up to 12 capture times within the scripted session.'
        }
        if (!$flags.Env) { $flags.Env = @{} }
        New-Item -ItemType Directory -Path (Join-Path $root '.codex-work\shots') -Force | Out-Null
        $flags.Env['DX12_CROWN_BENCH_SHOTS'] = ($Shots | Sort-Object | ForEach-Object { $_.ToString('0.###', [Globalization.CultureInfo]::InvariantCulture) }) -join ','
    }
    if ($ShadowAB) { $flags.ShadowAB = $true }
    if ($ShadowR2) { $flags.ShadowR2 = $true }
    if ($PassTiming -gt 0) { $flags.PassTiming = $PassTiming }
    if ($KernelProfile -and $b -ne 'jolt') { $flags.KernelProfile = $true }
    $session = & (Join-Path $PSScriptRoot 'Start-CrownCity.ps1') @flags -PassThru
    $game = $session.Process
    # AI_NAV_CROWN_BENCH_THROTTLE. On 2026-12-22 the laptop firmware dropped the
    # CPU from 4 GHz to 0.2 GHz about 25 s into a run. Every pass then looks
    # 2x slower (more water steps per frame), so such numbers must not be used.
    $speed = Start-Job { Get-Counter '\Processor Information(_Total)\% Processor Performance' -SampleInterval 1 -MaxSamples 900 -ErrorAction SilentlyContinue |
        ForEach-Object { [int]$_.CounterSamples[0].CookedValue } }
    try {
        $handle = $game.Handle
        $deadline = (Get-Date).AddSeconds($Seconds + 180)
        if (-not $game.WaitForExit([Math]::Max(0, [int]($deadline - (Get-Date)).TotalMilliseconds))) {
            $game.Kill()
            throw "[$b] benchmark exceeded its time limit"
        }
        $rates = @(Receive-Job $speed)
        $slow = @($rates | Where-Object { $_ -lt 60 }).Count
        if ($slow -gt 2) { Write-Warning "[$b] INVALID TIMING: firmware throttled the CPU (under 60% speed) for $slow of $($rates.Count) s." }
        else { Write-Host "[$b] CPU speed ok, lowest $(($rates | Measure-Object -Minimum).Minimum)% over $($rates.Count) s" }
        $log = $session.Log
        if ($game.ExitCode -ne 0 -or !(Test-Path -LiteralPath $log) -or
            !(Select-String -LiteralPath $log -Pattern '^\[CrownBench\] end ' -Quiet) -or
            (Select-String -LiteralPath $log -Pattern '^\[(Crown|Fracture|Assembly)\] FAIL' -Quiet)) {
            throw "[$b] benchmark incomplete, exit $($game.ExitCode). See $log"
        }
        $logs += $log
        if ($Shots.Count) {
            $saved = @(Select-String -LiteralPath $log -Pattern '^\[CrownShot\] saved ' | ForEach-Object { $_.Line.Substring(18) })
            foreach ($item in $saved) { Write-Host (Join-Path $root $item) }
            if ($saved.Count -ne $Shots.Count) { throw "[$b] captured $($saved.Count) of $($Shots.Count) frames. See $log" }
        }
        Write-Host "[$b] completed $log"
    } finally { Stop-Job $speed; Remove-Job $speed -Force; $game.Dispose() }
}
if ($PassThru) { return $logs }
& (Join-Path $PSScriptRoot 'Analyze-CrownLog.ps1') -Log $logs
foreach ($l in $logs) { Select-String -Path $l -Pattern '^\[CrownBench\] (end|switch|look|flood)|^\[CrownSun\]|^\[Water\]|^\[CrownWater\]|^\[Crown\] (exit|physics)|^\[FracturePose\] checked|^\[CrownBattle\] (result|outcome)|failed' | ForEach-Object { "  $(Split-Path $l -Leaf): $($_.Line)" } }

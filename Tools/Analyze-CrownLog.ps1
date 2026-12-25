# AI_NAV_FRACTURE_PHYSICS
# Frame-time breakdown of a test-build log (.codex-work\logs\crown-test-*.log,
# written by Start-CrownCity.ps1 -Test): where the frame goes (render wait,
# command recording, simulation), the physics steps by active bodies and rate,
# and how far the simulation fell behind real time (pendingMs).
param([string[]]$Log)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $Log) { $Log = @((Get-ChildItem (Join-Path $root '.codex-work\logs') -Filter 'crown-test-*.log' | Sort-Object LastWriteTime | Select-Object -Last 1).FullName) }
function Median($a) { $s = @($a | Sort-Object); if (-not $s.Count) { return 0 }; $s[[int]($s.Count / 2)] }
function P($a, $q) { $s = @($a | Sort-Object); if (-not $s.Count) { return 0 }; $s[[Math]::Min($s.Count - 1, [int]($s.Count * $q))] }
# Aggregate timestamps from the existing DIRECT graph. A frame may run
# several shallow-water substeps. Summing by serial before taking
# percentiles avoids mistaking a single dispatch for a whole frame.
function Show-CrownWaterTiming([string]$Path) {
    $bySerial = @{}
    foreach ($line in [IO.File]::ReadLines($Path)) {
        if ($line -notmatch '^\[IsekaiGpuPassTiming\] recordingSerial=(\d+) .*name="((Water|Flood)/\w+)".*gpuMs=([\d.]+)') { continue }
        $id = $Matches[1]
        $name = $Matches[2]
        $group = $Matches[3]
        $ms = [double]::Parse($Matches[4], [Globalization.CultureInfo]::InvariantCulture)
        if (!$bySerial.ContainsKey($id)) { $bySerial[$id] = @{} }
        $row = $bySerial[$id]
        $row[$name] += $ms
        $row[$group] += $ms
        if ($name -eq 'Water/Balance') { $row['steps'] += 1 }
    }
    $wet = @($bySerial.Values | Where-Object { $_.ContainsKey('Flood/Sheet') })
    if (!$wet.Count) { return }
    "  Water GPU, {0} sampled wet frames, {1} substeps, ms per frame" -f $wet.Count, (($wet | ForEach-Object { $_['steps'] }) | Measure-Object -Sum).Sum
    $keys = $wet | ForEach-Object { $_.Keys } | Sort-Object -Unique
    foreach ($name in $keys) {
        if ($name -eq 'steps') { continue }
        $times = @($wet | ForEach-Object { [double]($_[$name]) } | Sort-Object)
        "    {0,-17} median {1,6:F3} p95 {2,6:F3} max {3,7:F3}" -f $name, $times[[int][math]::Floor(.5*($times.Count-1))], $times[[int][math]::Floor(.95*($times.Count-1))], $times[-1]
    }
}
foreach ($path in $Log) {
    "== $(Split-Path $path -Leaf)"
    Show-CrownWaterTiming (Resolve-Path -LiteralPath $path).Path
    Select-String -Path $path -Pattern '^\[FracturePhysics\] backend' | Select-Object -First 1 | ForEach-Object { '  ' + $_.Line }
    $frames = Select-String -Path $path -Pattern '^\[CrownFrame\] frame=(\d+) dt=([0-9.]+) wait=([0-9.]+) record=([0-9.]+) present=([0-9.]+) simulation=([0-9.]+)' | ForEach-Object {
        $m = $_.Matches[0].Groups
        [pscustomobject]@{ frame = [int]$m[1].Value; dt = [double]$m[2].Value; wait = [double]$m[3].Value; record = [double]$m[4].Value; sim = [double]$m[6].Value }
    } | Where-Object { $_.frame -gt 60 }
    if ($frames) {
        "  frames sampled {0}: dt median {1:F1} ms (p90 {2:F1}, max {3:F1}), fps median {4:F0}" -f $frames.Count, (Median $frames.dt), (P $frames.dt 0.9), (P $frames.dt 1), (1000 / [Math]::Max(0.001, (Median $frames.dt)))
        foreach ($b in @(@('simulation < 5 ms', { $_.sim -lt 5 }), @('simulation 5-20 ms', { $_.sim -ge 5 -and $_.sim -lt 20 }), @('simulation >= 20 ms', { $_.sim -ge 20 }))) {
            $g = @($frames | Where-Object $b[1])
            if ($g.Count) { "  {0,-20} frames {1,4}: dt {2,6:F1}  wait {3,6:F2}  record {4,5:F2}  simulation {5,6:F2}" -f $b[0], $g.Count, (Median $g.dt), (Median $g.wait), (Median $g.record), (Median $g.sim) }
        }
    }
    $steps = Select-String -Path $path -Pattern '^\[AssemblyTime\] tick=(\d+) bodies=(\d+) active=(\d+) pairs=(\d+) solve=([0-9.]+) pose=([0-9.]+) stress=([0-9.]+) fracture=([0-9.]+) hz=(\d+) pendingMs=([0-9.]+)' | ForEach-Object {
        $m = $_.Matches[0].Groups
        [pscustomobject]@{ active = [int]$m[3].Value; bodies = [int]$m[2].Value; solve = [double]$m[5].Value; pose = [double]$m[6].Value; hz = [int]$m[9].Value; pending = [double]$m[10].Value }
    }
    if ($steps) {
        "  physics steps sampled {0}: pending (behind real time) median {1:F0} ms, max {2:F0} ms; bodies max {3}" -f $steps.Count, (Median $steps.pending), (P $steps.pending 1), (P $steps.bodies 1)
        $steps | Group-Object { '{0,5}-{1,5} hz={2,3}' -f ([Math]::Floor($_.active / 4000) * 4000), ([Math]::Floor($_.active / 4000) * 4000 + 3999), $_.hz } | Sort-Object Name | ForEach-Object {
            "    active {0}  n={1,4}  CPU wait for the step median {2,6:F2} (p90 {3,6:F2})  pose {4,5:F2}" -f $_.Name, $_.Count, (Median $_.Group.solve), (P $_.Group.solve 0.9), (Median $_.Group.pose)
        }
    }
}

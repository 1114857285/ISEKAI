param()

# Parser unit fixture only. Never executes the game or represents a run.
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$parser=Join-Path $root 'Tools/SettlementDesign/Measure-MapGpuFrameRun.ps1'
. (Join-Path $PSScriptRoot '../IsekaiProjectTemp.ps1')
$fixture=Join-Path (Get-IsekaiProjectTemp -ProjectRoot (Join-Path $PSScriptRoot '../..') -Kind test) ('isekai-synthetic-perf-parser-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $fixture
$identity=Join-Path $fixture 'launch.json'
$stdout=Join-Path $fixture 'stdout.log'
$legacy=Join-Path $fixture 'inspection.json'
$written=[Text.UTF8Encoding]::new($false)
$round=18
$visit=11

function Write-TestLog([string]$Variant,[int]$frames=1800) {
    $lines=[Collections.Generic.List[string]]::new()
    if ($Variant -ne 'no_memory') {
        $mountPid=if($Variant -eq 'wrong_entry_pid'){100}else{99}
        $fightingTime=if($Variant -eq 'reversed_entry'){16.0}else{241.0}
        $lines.Add("[CloudbreakEntryTiming] round=$round pid=$mountPid milestone=staged elapsedMs=30.5")
        if($Variant -ne 'missing_entry'){
            $lines.Add("[CloudbreakEntryTiming] round=$round pid=99 milestone=fighting elapsedMs=$fightingTime")
        }
    }
    for($n=1;$n -le $frames;$n++) {
        $a=$n*5000
        $b=$a+2500
        if($Variant -ne 'missing_gpu' -or $n -ne 99) {
            $lines.Add("[IsekaiMapGpuFrame] frame=$n visitBegin=$visit visitEnd=$visit fence=$($n * 2) tickBegin=$a tickEnd=$b frequencyHz=2000000 gpuMs=1.250000")
        }
        if($Variant -ne 'missing_cpu' -or $n -ne $frames) {
            $cpuMs=if($Variant -eq 'stitched_ladder' -and $n -gt 901){'40.500000'}else{'4.500000'}
            $lines.Add("[IsekaiMapCpuFrame] frame=$n visitBegin=$visit visitEnd=$visit cpuMs=$cpuMs")
        }
        if ($Variant -eq 'missing_tag' -and $n -eq $frames) { continue }
        $roundEnd=if($Variant -eq 'wrong_round' -and $n -eq 23) {$round+1} else {$round}
        $phaseEnd=if($Variant -eq 'cross_phase' -and $n -eq 400) {'settlement'} else {'fighting'}
        $step=if($Variant -eq 'frozen') {6} else {$n}
        $seats=if($Variant -eq 'no_ladder'){0}
            elseif($Variant -eq 'contiguous_ladder'){[int]($n -gt 1)}
            elseif($Variant -eq 'stitched_ladder'){[int]($n -ne 901)}
            else{[int]($n -le 6)}
        $lines.Add("[CloudbreakPerfFrame] frame=$n roundBegin=$round roundEnd=$roundEnd phaseBegin=fighting phaseEnd=$phaseEnd step=$step attack=144 defense=96 ladderSeats=$seats")
        if ($Variant -eq 'no_memory' -or ($Variant -eq 'missing_memory' -and $n -eq $frames)) { continue }
        if ($Variant -eq 'unavailable_memory' -and $n -eq 456) {
            $lines.Add("[CloudbreakResidentFrameUnavailable] frame=$n error=5")
            continue
        }
        $process=if($Variant -eq 'other_pid' -and $n -eq 20){100}else{99}
        $bytes=if($n -eq 1799){1700MB}else{1200MB}
        $peak=if($Variant -eq 'earlier_peak'){4097MB}
            elseif($Variant -eq 'transient_peak' -and $n -ge 88){4097MB}
            elseif($Variant -eq 'falling_peak' -and $n -eq 45){1600MB}
            else{1800MB}
        $memoryLine="[CloudbreakResidentFrame] frame=$n pid=$process bytes=$bytes processPeakBytes=$peak"
        $lines.Add($memoryLine)
        if($Variant -eq 'duplicate_memory' -and $n -eq 70){$lines.Add($memoryLine)}
    }
    if ($Variant -in 'ok','gpu_memory_fault','gpu_memory_duplicate') {
        # Auxiliary/out-of-window samples must not change the tested peak.
        $lines.Add('[IsekaiMapGpuMemory] fence=119 node=0 segment=local usageBytes=9999 budgetBytes=2')
        $lines.Add('[IsekaiMapGpuMemory] fence=120 node=0 segment=local usageBytes=1500 budgetBytes=1900')
        if ($Variant -eq 'gpu_memory_fault') {
            $lines.Add('[IsekaiMapGpuMemory] fence=3600 node=0 segment=local hr=0x887A0005')
        } else {
            $lines.Add('[IsekaiMapGpuMemory] fence=3600 node=0 segment=local usageBytes=1700 budgetBytes=1600')
        }
        if ($Variant -eq 'gpu_memory_duplicate') {
            $lines.Add('[IsekaiMapGpuMemory] fence=3600 node=0 segment=local usageBytes=1 budgetBytes=2000')
        }
    }
    $ring=if($Variant -eq 'lost_footer') {1} else {0}
    $lines.Add("[IsekaiMapGpuFrameEnd] recorded=$frames submitted=$frames collected=$frames ringFull=$ring cancelled=0 unfenced=0 invalid=0 completed=1")
    [IO.File]::WriteAllLines($stdout,$lines,$written)
}

function Read-TimingFixture([int]$frames=1800) {
    & $parser -SessionPath $fixture -SceneVisit $visit -FirstFrame 1 -LastFrame $frames -CloudbreakRound $round |
        ConvertFrom-Json
}

try {
    $manifest=@{
        mode='ordinary_human_play_with_native_archive'; pid=99; executableSha256=('a'*64)
        ordinaryPresentation=$true; frameTimingEnabled=$true; campaignSavingEnabled=$false; bridgeEnabled=$false
        cloudbreakResidentWorkingSetEnabled=$true
        cloudbreakEntryTimingEnabled=$true
    }
    [IO.File]::WriteAllText($identity,($manifest | ConvertTo-Json -Compress),$written)
    Write-TestLog 'ok'
    $sample=Read-TimingFixture
    $gpuMemory=$sample.gpuLocalMemory
    if ($gpuMemory.status -cne 'sampled_not_continuous_peak' -or $gpuMemory.samples -ne 2 -or
        ($gpuMemory.fences -join ',') -ne '120,3600' -or $gpuMemory.sampledPeakUsageBytes -ne 1700 -or
        $gpuMemory.minimumOsBudgetBytes -ne 1600 -or $gpuMemory.maximumOsBudgetBytes -ne 1900 -or
        $gpuMemory.overBudgetSamples -ne 1) { throw 'Local VRAM was joined by frame range instead of exact submitted fences.' }
    if($sample.samples -ne 1800 -or $sample.p95 -ne 1.25 -or $sample.cpuP95 -ne 4.5 -or
        $sample.cloudbreak.ladderSeatFrames -ne 6 -or $sample.cloudbreak.ladderTrafficGpuP95 -ne 1.25 -or
        $sample.cloudbreak.ladderTrafficContiguousFrames -ne 6 -or $sample.cloudbreak.ladderTrafficFirstFrame -ne 1 -or
        $sample.cloudbreak.ladderTrafficLastFrame -ne 6 -or
        $sample.cloudbreak.ladderTrafficMeetsSampleFloor -or $sample.cloudbreak.cpuP99 -ne 4.5 -or
        $sample.cloudbreak.status -cne 'timing_only_not_visual_or_acceptance' -or
        $sample.cloudbreak.gameResidentWorkingSet.status -cne 'within_budget_through_last_frame' -or
        $sample.cloudbreak.gameResidentWorkingSet.budgetBytes -ne 4096MB -or
        $sample.cloudbreak.gameResidentWorkingSet.sampledPeakBytes -ne 1700MB -or
        $sample.cloudbreak.gameResidentWorkingSet.lastProcessPeakBytes -ne 1800MB -or
        $sample.cloudbreak.gameResidentWorkingSet.samples -ne 1800 -or
        $sample.cloudbreak.entryTiming.stagedToFightingMs -ne 210.5 -or
        $sample.cloudbreak.entryTiming.firstEntryRequestOfProcess -ne $false) {
        throw 'The synthetic stable-series report returned incorrect fields or implied an acceptance.'
    }
    Write-TestLog 'stitched_ladder' 1801
    $split=(Read-TimingFixture 1801).cloudbreak
    if($split.ladderSeatFrames -ne 1800 -or $split.ladderTrafficContiguousFrames -ne 900 -or
        $split.ladderTrafficFirstFrame -ne 1 -or $split.ladderTrafficLastFrame -ne 900 -or
        $split.ladderTrafficMeetsSampleFloor -or $split.ladderTrafficCpuP95 -ne 4.5) {
        throw 'A gap was stitched into a qualified ladder window or P95 included a different segment.'
    }
    Write-TestLog 'contiguous_ladder' 1801
    $continuous=(Read-TimingFixture 1801).cloudbreak
    if(!$continuous.ladderTrafficMeetsSampleFloor -or $continuous.ladderTrafficContiguousFrames -ne 1800 -or
        $continuous.ladderTrafficFirstFrame -ne 2 -or $continuous.ladderTrafficLastFrame -ne 1801) {
        throw 'Exactly 1800 continuous ladder frames were not recognized.'
    }
    Write-TestLog 'no_ladder'
    $unoccupied=(Read-TimingFixture).cloudbreak
    if($unoccupied.ladderSeatFrames -ne 0 -or $unoccupied.ladderTrafficContiguousFrames -ne 0 -or
        $null -ne $unoccupied.ladderTrafficFirstFrame -or $null -ne $unoccupied.ladderTrafficLastFrame -or
        $null -ne $unoccupied.ladderTrafficCpuP95 -or $null -ne $unoccupied.ladderTrafficGpuP95 -or
        $unoccupied.ladderTrafficMeetsSampleFloor) {
        throw 'An unoccupied arena reported a ladder performance window.'
    }
    foreach($case in @(
        @{type='missing_tag'; match='CPU, GPU and castle tag'},
        @{type='missing_cpu'; match='CPU, GPU and castle tag'},
        @{type='wrong_round'; match='rounds or phases'},
        @{type='cross_phase'; match='rounds or phases'},
        @{type='frozen'; match='without fixed-step progression'},
        @{type='missing_gpu'; match='Missing, duplicate or out of order'},
        @{type='lost_footer'; match='No complete queue characterization'},
        @{type='missing_memory'; match='working-set series is incomplete'},
        @{type='unavailable_memory'; match='native error 5'},
        @{type='other_pid'; match='wrong-process working-set'},
        @{type='falling_peak'; match='wrong-process working-set'},
        @{type='duplicate_memory'; match='wrong-process working-set'},
        @{type='wrong_entry_pid'; match='clock or process'},
        @{type='reversed_entry'; match='clock or process'},
        @{type='missing_entry'; match='no complete opted-in entry timing'}
    )) {
        Write-TestLog $case.type
        $rejected=$false
        try { $null=Read-TimingFixture } catch {
            if($_.Exception.Message -notlike ('*'+$case.match+'*')) { throw }
            $rejected=$true
        }
        if(!$rejected) { throw "Unexpected acceptance of synthetic failure $($case.type)." }
    }
    Write-TestLog 'transient_peak'
    if((Read-TimingFixture).cloudbreak.gameResidentWorkingSet.status -cne 'exceeded_budget_in_window') {
        throw 'A transient game-process peak above the budget was missed.'
    }
    Write-TestLog 'earlier_peak'
    if((Read-TimingFixture).cloudbreak.gameResidentWorkingSet.status -cne 'over_budget_at_or_before_first_frame') {
        throw 'Earlier lifetime peak was incorrectly attributed to this gameplay window.'
    }
    foreach ($variant in 'gpu_memory_fault','gpu_memory_duplicate') {
        Write-TestLog $variant
        $rejectedMemory=(Read-TimingFixture).gpuLocalMemory
        if ($rejectedMemory.status -cne 'unverified' -or $null -ne $rejectedMemory.sampledPeakUsageBytes) {
            throw "Partial or duplicate GPU memory receipts cannot support a window peak ($variant)."
        }
    }
    $manifest.Remove('cloudbreakResidentWorkingSetEnabled')
    $manifest.Remove('cloudbreakEntryTimingEnabled')
    [IO.File]::WriteAllText($identity,($manifest | ConvertTo-Json -Compress),$written)
    Write-TestLog 'no_memory'
    $oldCastle=Read-TimingFixture
    if($oldCastle.cloudbreak.gameResidentWorkingSet.status -cne 'not_recorded_on_this_launch' -or
        $oldCastle.cloudbreak.entryTiming.status -cne 'not_recorded_on_this_launch') {
        throw 'Earlier castle log supplied a working-set result without samples.'
    }
    Write-TestLog 'ok'
    [IO.File]::WriteAllText($legacy,(@{
        pid=99; sha256=('a'*64); marketJourney=$true; normalPresentation=$true; mapGpuTiming=$true
    } | ConvertTo-Json -Compress),$written)
    $old=& $parser -SessionPath $fixture -SceneVisit $visit -FirstFrame 1 -LastFrame 6 | ConvertFrom-Json
    if($old.samples -ne 6 -or $null -ne $old.cloudbreak -or $old.gpuLocalMemory.status -cne 'no_sample_in_window') { throw 'Existing map timing path changed.' }
    'Performance parser unit fixtures passed, including fence-bound local VRAM, auxiliary exclusion, missing/error/duplicate receipts, and previous frame and working-set checks. No game run.'
} finally {
    foreach($file in @($identity,$stdout,$legacy)) {
        if(Test-Path -LiteralPath $file -PathType Leaf) { Remove-Item -LiteralPath $file }
    }
    Remove-Item -LiteralPath $fixture
}

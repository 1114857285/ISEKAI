# Synthetic log checks only; no game, gameplay authority, or performance sign-off.
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$parser=Join-Path $PSScriptRoot '../Summarize-CloudbreakCpuStages.ps1'
. (Join-Path $PSScriptRoot '../IsekaiProjectTemp.ps1')
$fixture=Join-Path (Get-IsekaiProjectTemp -ProjectRoot (Join-Path $PSScriptRoot '../..') -Kind test) ('cloudbreak-submit-detail-'+[guid]::NewGuid().ToString('N')+'.log')

function Write-Fixture([string]$variant) {
    $rows=[Collections.Generic.List[string]]::new()
    for ($frame=1; $frame -le 5; ++$frame) {
        $wall=if ($frame -in @(2,3,5)) {'120.000000'} else {'16.000000'}
        $visit=if ($frame -eq 4) {4} else {5}
        if ($frame -ne 1 -or $variant -ne 'no_previous_frame') {
            $rows.Add("[IsekaiMapCpuFrame] frame=$frame visitBegin=$visit visitEnd=$visit cpuMs=$wall")
            $rows.Add("[CloudbreakPerfFrame] frame=$frame roundBegin=1 roundEnd=1 phaseBegin=fighting phaseEnd=fighting step=$frame attack=144 defense=96 ladderSeats=2")
        }
        if ($wall -eq '16.000000') { continue }
        $before=$frame-1
        $rows.Add("[CloudbreakCpuStages] frame=$frame visit=$visit round=1 stepBegin=$before stepEnd=$frame fixedSteps=1 wallMs=$wall simulationMs=10 surfaceModelsMs=15 voxelMs=12 graphMs=8 observationsMs=75")
        $rows.Add("[IsekaiMapThreadFrame] frame=$frame visitBegin=$visit visitEnd=$visit wallMs=$wall userMs=90 kernelMs=20")
        if ($variant -eq 'legacy' -or ($frame -eq 3 -and $variant -eq 'omitted')) { continue }
        $observed=if ($variant -eq 'unsampled_but_written') {0} else {1}
        $step=if ($frame -eq 3 -and $variant -eq 'wrong_step') {177} else {$frame}
        $rows.Add("[CloudbreakCpuSubmitDetail] frame=$frame visit=$visit round=1 step=$step computeCameraMs=2 bridgeBuildMs=51 bridgeWriteMs=21 runtimeTraceMs=0.1 runtimeSnapshotMs=0 gltfPruneMs=0.2 overlayDataMs=0.3 surfaceMarksMs=0.4 characterSubmitMs=12 bridgeSampled=$observed observationBytes=200 gltfBefore=15 gltfAfter=14 submissions=25")
    }
    $rows.Add('[IsekaiMapGpuFrameEnd] recorded=5 submitted=5 collected=5 ringFull=0 cancelled=0 unfenced=0 invalid=0 completed=1')
    [IO.File]::WriteAllLines($fixture,$rows)
}

try {
    Write-Fixture 'valid'
    $result=& $parser -LogPath $fixture -RequireSubmitDetail | ConvertFrom-Json
    if ($result.submitDetailsBound -ne 3 -or @($result.submitEpisodeOnsets).Count -ne 1 -or
        $result.submitEpisodeOnsets[0].frame -ne 2 -or $result.submitEpisodeOnsets[0].bridgeBuildMs -ne 51) {
        throw 'An in-progress episode or a different visit entered the onset sample.'
    }
    Write-Fixture 'no_previous_frame'
    $result=& $parser -LogPath $fixture -RequireSubmitDetail | ConvertFrom-Json
    if ($result.submitDetailsBound -ne 3 -or @($result.submitEpisodeOnsets).Count -ne 0) {
        throw 'An unavailable previous frame was treated as a healthy one.'
    }
    Write-Fixture 'legacy'
    $result=& $parser -LogPath $fixture | ConvertFrom-Json
    if ($result.boundFrames -ne 3 -or $result.submitDetailsBound -ne 0) { throw 'A legacy log acquired fake detail.' }
    foreach ($case in @(
        @{name='legacy'; error='does not cover'}, @{name='omitted'; error='does not cover'},
        @{name='wrong_step'; error='stale identity'}, @{name='unsampled_but_written'; error='inconsistent observation work'})) {
        Write-Fixture $case.name
        $rejected=$false
        try { $null=& $parser -LogPath $fixture -RequireSubmitDetail }
        catch {
            if ($_.Exception.Message -notlike ('*'+$case.error+'*')) { throw }
            $rejected=$true
        }
        if (!$rejected) { throw "Accepted invalid synthetic evidence: $($case.name)." }
    }
    'Cloudbreak submit detail: 7 synthetic evidence checks passed (offline only).'
} finally {
    if ([IO.File]::Exists($fixture)) { [IO.File]::Delete($fixture) }
}

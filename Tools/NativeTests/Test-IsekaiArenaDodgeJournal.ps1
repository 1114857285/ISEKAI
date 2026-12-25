#Requires -Version 7.4
param([Parameter(Mandatory)][string]$SessionPath)

$ErrorActionPreference='Stop'
$sessionDir=(Resolve-Path -LiteralPath $SessionPath).ProviderPath
$source=Join-Path $PSScriptRoot '../Verify-IsekaiAdventurerBoss.ps1'
$parseErrors=$null
$tokens=$null
$scriptAst=[System.Management.Automation.Language.Parser]::ParseFile($source,[ref]$tokens,[ref]$parseErrors)
if($parseErrors.Count){throw "Verifier failed to parse: $parseErrors"}
foreach($name in @('Test-BossRoundPlayer','Read-BossObservationTail','Add-BossDodgeRenderSample','Measure-BossDodgePresentation')){
    $fn=$scriptAst.Find({param($node) $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq $name},$false)
    if(!$fn){throw "Missing verifier function $name"}
    . ([scriptblock]::Create($fn.Extent.Text)) # load only named verifier functions; no gameplay launch
}

$entry=(Get-Content -LiteralPath (Join-Path $sessionDir 'adventurer-boss-auto.json') -Raw|ConvertFrom-Json).rounds[0]
$all=Get-Content -LiteralPath (Join-Path $sessionDir 'bridge/observe.jsonl') | ForEach-Object { ConvertFrom-Json -InputObject $_ }
$start=$all|Where-Object {$_.arenaSession.sessionId -eq $entry.round -and $_.player.action -ceq 'Dodge' -and
    $_.arenaSession.playerPresentation.action -cne 'Dodge'} | Select-Object -First 1
if(!$start){throw 'Fixture needs the first native Dodge frame with the preceding view still published.'}
$presented=@($all|Where-Object {$_.arenaSession.sessionId -eq $entry.round -and
    $_.arenaSession.playerPresentation.action -ceq 'Dodge' -and $_.arenaSession.playerPresentation.actionSerial -eq $start.player.actionSerial})
if($presented.Count -lt 2){throw 'Fixture needs the genuine matching render submissions.'}
$missed=@($all|Where-Object {$_.arenaSession.sessionId -eq $entry.round -and $_.frame -gt $presented[-1].frame -and
    $_.player.action -cne 'Dodge' -and $_.arenaSession.playerPresentation.action -cne 'Dodge'}|Select-Object -First 3)
if($missed.Count -ne 3){throw 'Fixture needs three valid later polls after the short action.'}

function New-Run([long]$generation){
    @{round=$entry.round;entryFrame=$entry.entryFrame;actor=$entry.actor;actorGeneration=$generation;
        dodgePresentation=[Collections.Generic.List[object]]::new()}
}
function Expect-Failure([scriptblock]$action,[string]$message){
    try { & $action } catch { if($_.Exception.Message -like $message){return};throw }
    throw "Missing expected failure: $message"
}

$run=New-Run $entry.actorGeneration
Measure-BossDodgePresentation $run $start $null
foreach($sample in $missed){Measure-BossDodgePresentation $run $sample $null}
$row=$run.dodgePresentation[0]
if($row.status -ne 'authored_submission_observed' -or $row.witnessSource -ne 'native_observation_journal' -or
    $row.submittedFrames -ne $presented.Count -or $row.firstSubmittedFrame -ne $presented[0].arenaSession.playerPresentation.frame){
    throw 'The native journal did not recover all matching view submissions across a skipped polling interval.'
}

$wrong=New-Run ($entry.actorGeneration+1)
Expect-Failure {Measure-BossDodgePresentation $wrong $start $null; foreach($sample in $missed){Measure-BossDodgePresentation $wrong $sample $null}} '*no matching live or journaled render submission*'
$fallback=New-Run $entry.actorGeneration
$bad=$presented[0]|ConvertTo-Json -Depth 70 -Compress|ConvertFrom-Json
$bad.arenaSession.playerPresentation.submitted=$false
Expect-Failure {Measure-BossDodgePresentation $fallback $start $null; Measure-BossDodgePresentation $fallback $bad $null} '*did not submit the authored model*'

$early=New-Run $entry.actorGeneration
Measure-BossDodgePresentation $early $start $null
Measure-BossDodgePresentation $early $presented[0] $null
if($early.dodgePresentation[0].witnessSource -ne 'live_poll'){throw 'Current live render should still be preferred.'}
Write-Output "PASS: native journal recovered $($row.submittedFrames) real Dodge render samples (first $($row.firstSubmittedFrame)); live priority and wrong generation / actual fallback guards intact. No game launched."

# Offline only: run the actual shortcut, CMD dispatcher, PowerShell parameter
# binder and launch preparation in a private copy with an empty EXE.
$ErrorActionPreference = 'Stop'
if ($MyInvocation.InvocationName -eq '.') {
    # This file is dot-sourced only as the isolated launcher's environment helper.
    . (Join-Path $env:ISEKAI_TNT_TEST_PROJECT 'Tools\IsekaiLaunchEnvironment.ps1')
    function Get-Process { }
    function Start-Process {
        param($FilePath,$WorkingDirectory,$WindowStyle,[switch]$PassThru,
            $RedirectStandardInput,$RedirectStandardOutput,$RedirectStandardError)
        if ($FilePath -cne (Join-Path $env:ISEKAI_TNT_TEST_FIXTURE 'x64\Release\ISEKAI.exe') -or
            $WorkingDirectory -cne $env:ISEKAI_TNT_TEST_FIXTURE -or (Get-Item -LiteralPath $FilePath).Length -ne 0 -or
            $WindowStyle -cne 'Normal' -or !$PassThru) { throw 'Expected only the empty visible-launch fixture.' }
        if ($env:DX12_ISEKAI_SCENE_PREVIEW -cne 'tnt-arena' -or $env:DX12_ISEKAI_SKIP_ORIGIN_SELECTION -cne '1' -or
            $env:DX12_CHARACTER_CONTACT_TRACE -cne '1' -or
            $env:DX12_ISEKAI_SESSION_SAVE -cne '0' -or $env:DX12_ISEKAI_ARENA_ADVENTURER_ENDURANCE -or
            $env:DX12_AI_BRIDGE -cne '0' -or $env:DX12_AI_BRIDGE_COMMANDS -cne '0' -or
            $env:DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY -or $env:DX12_BORDERLESS_FULLSCREEN -cne '1') {
            throw 'Wrong arena, save, input or presentation policy.'
        }
        [pscustomobject]@{Id=4242; StartTime=[datetime]::UtcNow}
    }
    return
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $root 'Tools/IsekaiProjectTemp.ps1')
$temp = Get-IsekaiProjectTemp -ProjectRoot $root -Kind test
$fixture = Join-Path $temp ('isekai-tnt-entry-' + [guid]::NewGuid().ToString('N'))
$seed = @{
    ISEKAI_TNT_TEST_PROJECT = $root
    ISEKAI_TNT_TEST_FIXTURE = $fixture
    DX12_ISEKAI_SCENE_PREVIEW = 'adventurer-arena'
    DX12_ISEKAI_ARENA_ADVENTURER_ENDURANCE = '1'
    DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY = '1'
    DX12_AI_BRIDGE_COMMANDS = '1'
    DX12_ISEKAI_SESSION_SAVE = '1'
    DX12_INPUT_BINDINGS_PATH = (Join-Path $fixture 'fixture-keys.ini')
}
$saved = @{}
try {
    Write-Host 'TNT arena: offline launcher fixture only, no game or physics.'
    $null = New-Item -ItemType Directory -Path (Join-Path $fixture 'Tools'),(Join-Path $fixture 'x64\Release')
    $null = New-Item -ItemType File -Path (Join-Path $fixture 'x64\Release\ISEKAI.exe')
    Copy-Item -LiteralPath (Join-Path $root 'StartGame.cmd'),(Join-Path $root 'StartTntArena.cmd') -Destination $fixture
    Copy-Item -LiteralPath (Join-Path $root 'Tools\Start-IsekaiManualObservation.ps1') -Destination (Join-Path $fixture 'Tools')
    Copy-Item -LiteralPath $PSCommandPath -Destination (Join-Path $fixture 'Tools\IsekaiLaunchEnvironment.ps1')
    foreach ($name in $seed.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name,'Process')
        [Environment]::SetEnvironmentVariable($name,$seed[$name],'Process')
    }
    $output = @('' | & $env:ComSpec /d /c call (Join-Path $fixture 'StartTntArena.cmd'))
    if ($LASTEXITCODE -ne 0) { throw "TNT shortcut failed: $output" }
    $receipts = @(Get-ChildItem -LiteralPath (Join-Path $fixture '.codex-work') -Recurse -Filter 'launch.json')
    if ($receipts.Count -ne 1) { throw 'Expected exactly one TNT launch receipt.' }
    $receipt = Get-Content -Raw -LiteralPath $receipts[0].FullName | ConvertFrom-Json
    if ($receipt.pid -ne 4242 -or $receipt.launchProfile -cne 'ordinary_tnt_arena' -or !$receipt.tntArenaTrial -or
        $receipt.approvedAdventurerTrial -or $receipt.arenaEnduranceRequested -or $receipt.campaignSavingEnabled -or
        $receipt.bridgeEnabled -or $receipt.ownedLiveObserverPid) { throw 'Wrong human-play launch receipt.' }
    $launch = Get-Command (Join-Path $fixture 'Tools\Start-IsekaiManualObservation.ps1')
    $sets = @($launch.ParameterSets | Where-Object { $_.Parameters.Name -contains 'TntArenaTrial' })
    if ($sets.Count -ne 1 -or ($sets[0].Parameters.Name -match 'ApprovedAdventurerTrial|SiegeTestMap|LegionTiming')) {
        throw 'TNT practice can be mixed with another scenario.'
    }
    Write-Host 'TNT shortcut, scenario isolation, controls, save isolation and receipt passed (stub process).'
} finally {
    foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name,$saved[$name],'Process') }
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        $owned = (Resolve-Path -LiteralPath $fixture).Path
        if ((Split-Path -Parent $owned) -eq $temp.TrimEnd('\','/') -and
            (Split-Path -Leaf $owned) -match '^isekai-tnt-entry-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $owned -Recurse -Force
        }
    }
}

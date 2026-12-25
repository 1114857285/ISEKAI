$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
. (Join-Path $root 'Tools\IsekaiLaunchEnvironment.ps1')

# Run the actual parameter binder and launch preparation from a throwaway
# directory. The executable fixture is empty and Start-Process is replaced;
# no game, real child process, live input, or campaign save is used.
. (Join-Path $root 'Tools/IsekaiProjectTemp.ps1')
$temp = Get-IsekaiProjectTemp -ProjectRoot $root -Kind test
$fixture = Join-Path $temp ('isekai-siege-entry-' + [guid]::NewGuid().ToString('N'))
$prior = @{}
foreach ($entry in (Get-ChildItem Env: | Where-Object Name -Like 'DX12_*')) { $prior[$entry.Name] = $entry.Value }
$planned = New-Object 'System.Collections.Generic.List[object]'
$checks = 0
$localExe = Join-Path $fixture 'x64\Release\ISEKAI.exe'
$foreignExe = Join-Path $temp 'isekai-foreign-worktree\x64\TeravaReview\ISEKAI.exe'
$mockRunning = @()

function Get-Process { $mockRunning }
function Start-Process {
    param($FilePath,$WorkingDirectory,$WindowStyle,[switch]$PassThru,$RedirectStandardInput,$RedirectStandardOutput,$RedirectStandardError)
    if ($FilePath -cne (Join-Path $fixture 'x64\Release\ISEKAI.exe') -or $WorkingDirectory -cne $fixture -or
        $WindowStyle -cne 'Normal' -or !$PassThru -or (Get-Item -LiteralPath $FilePath).Length -ne 0) {
        throw 'Expected only the empty local launch fixture.'
    }
    $planned.Add([pscustomobject]@{
        Map = $env:DX12_ISEKAI_SIEGE_TEST_MAP
        Scene = $env:DX12_ISEKAI_SCENE_PREVIEW
        Save = $env:DX12_ISEKAI_SESSION_SAVE
        Bridge = $env:DX12_AI_BRIDGE
        Commands = $env:DX12_AI_BRIDGE_COMMANDS
        Runtime = $env:DX12_AI_RUNTIME
        ArchiveDirectory = $env:DX12_AI_RUNTIME_DIR
        SortieObservation = $env:DX12_ISEKAI_CLOUDBREAK_SORTIE_OBSERVE
        Trial = $env:DX12_ISEKAI_CLOUDBREAK_DEFENDER_TRIAL
        Forced = $env:DX12_ISEKAI_CLOUDBREAK_FORCE_RECAP
        AutomationInputOnly = $env:DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY
        Bindings = $env:DX12_INPUT_BINDINGS_PATH
    })
    [pscustomobject]@{Id=4242; StartTime=[DateTime]::UtcNow}
}
function Assert-ManualEntry($condition,$message) {
    if (!$condition) { throw $message }
    ++$script:checks
}

try {
    $null = New-Item -ItemType Directory -Path (Join-Path $fixture 'Tools'), (Join-Path $fixture '.codex-work'), (Join-Path $fixture 'x64\Release')
    $null = New-Item -ItemType File -Path (Join-Path $fixture 'x64\Release\ISEKAI.exe')
    $inputPath = Join-Path $fixture 'keys from player.ini'
    $null = New-Item -ItemType File -Path $inputPath
    Copy-Item -LiteralPath (Join-Path $root 'StartSiegeMaps.cmd'),(Join-Path $root 'StartSiegePractice.cmd') -Destination $fixture
    $null = New-Item -ItemType File -Path (Join-Path $fixture 'StartGame.cmd') -Value "@echo off`r`necho forwarding=%~1`r`nexit /b 0`r`n"
    $shortcut = Join-Path $fixture 'StartSiegeMaps.cmd'
    $alias = Join-Path $fixture 'StartSiegePractice.cmd'
    $stdout = @(& $env:ComSpec /d /c call $shortcut)
    Assert-ManualEntry ($LASTEXITCODE -eq 1 -and !($stdout -like 'forwarding=*') -and
        [bool]($stdout -like '*Incomplete arena workspace*')) 'A copied CMD without the arena host must fail before forwarding.'
    Copy-Item -LiteralPath (Join-Path $root 'Tools\IsekaiLaunchEnvironment.ps1'),(Join-Path $root 'Tools\Start-IsekaiManualObservation.ps1') -Destination (Join-Path $fixture 'Tools')
    $launch = Join-Path $fixture 'Tools\Start-IsekaiManualObservation.ps1'
    Assert-ManualEntry ((Get-Command Start-Process).CommandType -eq 'Function') 'The process stub is not bound.'

    foreach ($entryCmd in @($shortcut,$alias)) {
        $stdout = @(& $env:ComSpec /d /c call $entryCmd)
        Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'forwarding=siege-castle') -and
            [bool]($stdout -like '*Workspace:*')) 'Both arena shortcuts should default to Highridge and identify their workspace.'
        $stdout = @(& $env:ComSpec /d /c call $entryCmd CiTy)
        Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'forwarding=siege-city')) 'Both shortcuts must forward the city selection.'
        $stdout = @(& $env:ComSpec /d /c call $entryCmd castle city)
        Assert-ManualEntry ($LASTEXITCODE -eq 2 -and !($stdout -like 'forwarding=*')) 'Two map arguments must not reach StartGame.'
    }

    $mockRunning = @([pscustomobject]@{Id=4100;Path=$foreignExe})
    foreach ($map in @('CASTLE','City')) {
        $env:DX12_ISEKAI_SIEGE_TEST_MAP = 'stale-map'
        $env:DX12_ISEKAI_SCENE_PREVIEW = 'stale-scene'
        $env:DX12_ISEKAI_SESSION_SAVE = '1'
        $env:DX12_AI_BRIDGE_COMMANDS = '1'
        $env:DX12_AI_RUNTIME = '1'
        $env:DX12_AI_RUNTIME_DIR = Join-Path $fixture 'unrelated native archive'
        $env:DX12_ISEKAI_CLOUDBREAK_SORTIE_OBSERVE = '1'
        $env:DX12_ISEKAI_CLOUDBREAK_DEFENDER_TRIAL = '1'
        $env:DX12_ISEKAI_CLOUDBREAK_FORCE_RECAP = '1'
        $env:DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY = '1'
        $env:DX12_INPUT_BINDINGS_PATH = $inputPath
        & $launch -SiegeTestMap $map
        $entry = $planned[$planned.Count - 1]
        Assert-ManualEntry ($entry.Map -ceq $map.ToLowerInvariant() -and $entry.Scene -ceq 'siege-arena') 'Selector did not receive the canonical native map ID.'
        Assert-ManualEntry ($entry.Save -ceq '0' -and $entry.Bridge -ceq '0' -and $entry.Commands -ceq '0') 'Manual map play exposed a write or input bridge.'
        Assert-ManualEntry ($entry.Runtime -ceq '0' -and !$entry.ArchiveDirectory -and !$entry.SortieObservation) 'Ordinary play must not inherit or start high-volume observation.'
        Assert-ManualEntry (!$entry.Trial -and !$entry.Forced -and !$entry.AutomationInputOnly) 'A stale diagnostic leaked into normal arena play.'
        Assert-ManualEntry ($entry.Bindings -cne $inputPath -and (Test-Path -LiteralPath $inputPath) -and (Test-Path -LiteralPath $entry.Bindings)) 'Player key bindings were not staged as a private copy.'
        $receipt = Get-Content -Raw -LiteralPath (Join-Path (Split-Path -Parent $entry.Bindings) 'launch.json') | ConvertFrom-Json
        Assert-ManualEntry ($receipt.siegeTestMap -ceq $entry.Map -and $receipt.cloudbreakRosterPreset -ceq 'standard' -and !$receipt.cloudbreakForcedRecap) 'Launch receipt contradicts the selected profile.'
        Assert-ManualEntry ($receipt.launchProfile -ceq 'ordinary_siege_arena' -and $receipt.executablePath -ceq $localExe -and
            $receipt.workingDirectory -ceq $fixture) 'Arena was not attributed to its own project and executable.'
        Assert-ManualEntry ($receipt.mode -ceq 'ordinary_human_play' -and !$receipt.nativeArchiveEnabled -and
            !$receipt.snapshotArchive -and !$receipt.traceArchive) 'Ordinary receipt must not promise a native archive.'
    }
    Assert-ManualEntry ($planned.Count -eq 2) 'The same-named map preview blocked or replaced a local launch.'
    $blocked = $false
    try { & $launch } catch { $blocked = $_.Exception.Message -like '*PID 4100*Nothing was closed or attached*' }
    Assert-ManualEntry ($blocked -and $planned.Count -eq 2) 'General observation must keep its existing cross-project restriction.'
    $mockRunning += [pscustomobject]@{Id=4200;Path=$localExe.ToUpperInvariant()}
    $blocked = $false
    try { & $launch -SiegeTestMap city } catch { $blocked = $_.Exception.Message -like '*PID 4200*' -and $_.Exception.Message -notlike '*PID 4100*' }
    Assert-ManualEntry ($blocked -and $planned.Count -eq 2) 'Only the same local Release should block a second local arena.'
    $mockRunning = @()

    foreach ($invalid in @(
        @{SiegeTestMap='castle';CloudbreakDefenderTrial=$true},
        @{SiegeTestMap='city';CloudbreakForcedRecap=$true},
        @{CloudbreakForcedRecap=$true;RecordArena=$true},
        @{SiegeTestMap='unknown'}
    )) {
        $before = $planned.Count
        $runsBefore = @(Get-ChildItem -LiteralPath (Join-Path $fixture '.codex-work') -Directory).Count
        $rejected = $false
        try { & $launch @invalid } catch [System.Management.Automation.ParameterBindingException] { $rejected = $true }
        Assert-ManualEntry ($rejected -and $planned.Count -eq $before -and
            @(Get-ChildItem -LiteralPath (Join-Path $fixture '.codex-work') -Directory).Count -eq $runsBefore) 'Invalid profiles must fail before creating a session or starting a process.'
    }

    & $launch -SiegeTestMap city -RecordArena
    $recorded = $planned[$planned.Count - 1]
    $recordRun = Split-Path -Parent $recorded.Bindings
    $receipt = Get-Content -Raw -LiteralPath (Join-Path $recordRun 'launch.json') | ConvertFrom-Json
    Assert-ManualEntry ($recorded.Map -ceq 'city' -and $recorded.Scene -ceq 'siege-arena' -and $recorded.Save -ceq '0' -and
        $recorded.Bridge -ceq '0' -and $recorded.Commands -ceq '0' -and !$recorded.AutomationInputOnly) 'Opt-in must keep the ordinary no-save human selector.'
    Assert-ManualEntry ($recorded.Runtime -ceq '1' -and $recorded.SortieObservation -ceq '1' -and
        $recorded.ArchiveDirectory -ceq (Join-Path $recordRun 'runtime') -and $receipt.nativeArchiveEnabled -and
        $receipt.snapshotArchive -ceq (Join-Path $recorded.ArchiveDirectory 'snapshots.jsonl')) 'Opt-in should archive only this session.'
    & $launch -CloudbreakForcedRecap
    $diagnostic = $planned[$planned.Count - 1]
    Assert-ManualEntry (!$diagnostic.Map -and !$diagnostic.Scene -and $diagnostic.Trial -ceq '1' -and $diagnostic.Forced -ceq '1') 'The explicit Cloudbreak fixture was lost or retained a map preference.'
    & $launch -CloudbreakDefenderTrial
    $diagnostic = $planned[$planned.Count - 1]
    Assert-ManualEntry ($diagnostic.Trial -ceq '1' -and !$diagnostic.Forced -and !$diagnostic.Map) 'The historical trial must not inherit the forced recap.'
    & $launch
    $ordinary = $planned[$planned.Count - 1]
    Assert-ManualEntry (!$ordinary.Map -and !$ordinary.Scene -and !$ordinary.Trial -and !$ordinary.Forced) 'Observation without arguments must not inherit the previous fixture.'
    Assert-ManualEntry ($ordinary.Runtime -ceq '1') 'Explicit general observation must remain available.'

    # Exercise the real CMD routing with the build/game boundaries replaced
    # by local fixtures. It must never reach the actual game even on failure.
    Copy-Item -LiteralPath (Join-Path $root 'StartGame.cmd') -Destination $fixture -Force
    $buildStub = Join-Path $fixture 'Tools\BuildShort.ps1'
    Set-Content -LiteralPath $buildStub -Value 'param([string]$Configuration,[string]$Platform,[switch]$ProjectStorageOnly); if (!$ProjectStorageOnly -or $Configuration -cne "Release" -or $Platform -cne "x64") { exit 1 }; exit 0' -Encoding Ascii
    Set-Content -LiteralPath $launch -Value 'param([string]$SiegeTestMap,[switch]$RecordArena); "launch=$SiegeTestMap;record=$([bool]$RecordArena)"' -Encoding Ascii
    Set-Content -LiteralPath (Join-Path $fixture 'Tools\Start-IsekaiGame.ps1') -Value '"launch=ordinary"' -Encoding Ascii
    $startGame = Join-Path $fixture 'StartGame.cmd'
    $stdout = @(& $env:ComSpec /d /c call $startGame)
    Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'launch=ordinary') -and !($stdout -like '*Building the latest local code*')) 'Double-click/no args must launch the installed Release without compiling.'
    $stdout = @(& $env:ComSpec /d /c call $startGame build)
    Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'launch=ordinary') -and ($stdout -like '*Building the latest local code*')) 'Explicit build must compile using project-only storage before launching.'
    $stdout = @(& $env:ComSpec /d /c call $startGame siege-city)
    Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'launch=city;record=False')) 'The real CMD must not request recording in ordinary arena mode.'
    $stdout = @(& $env:ComSpec /d /c call $startGame build siege-city observe)
    Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'launch=city;record=True')) 'The real CMD did not forward explicit arena observation.'
    $stdout = @(& $env:ComSpec /d /c call $startGame observe-perf observe)
    Assert-ManualEntry ($LASTEXITCODE -eq 2 -and !($stdout -like 'launch=*')) 'An extra observation switch must be rejected outside the arena.'
    Set-Content -LiteralPath $buildStub -Value 'param([string]$Configuration,[string]$Platform,[switch]$ProjectStorageOnly); exit 42' -Encoding Ascii
    $stdout = @('' | & $env:ComSpec /d /c call $startGame build)
    Assert-ManualEntry ($LASTEXITCODE -eq 1 -and !($stdout -like 'launch=*') -and
        ($stdout -like '*old executable will NOT be launched*')) 'A failed build must stop before either game launcher, even if an old EXE exists.'
    $stdout = @(& $env:ComSpec /d /c call $startGame)
    Assert-ManualEntry ($LASTEXITCODE -eq 0 -and ($stdout -ccontains 'launch=ordinary')) 'A broken compiler must not prevent play of the installed Release.'

    . (Join-Path $root 'Tools\IsekaiOrdinaryBuildStorage.ps1')
    $installed = Split-Path -Parent $localExe
    $stage = (New-Item -ItemType Directory -Path (Join-Path $fixture 'x64/StartGameBuildStage')).FullName
    $stagedExe = Join-Path $stage 'ISEKAI.exe'
    $shader = 'fixture_game_ps.cso'
    Set-Content -LiteralPath $stagedExe -Value 'new exe' -Encoding Ascii
    Set-Content -LiteralPath (Join-Path $installed $shader) -Value 'old shader' -Encoding Ascii
    $oldExe = (Get-FileHash -LiteralPath $localExe).Hash
    $refused = $false
    try { Publish-IsekaiStagedRelease -ProjectRoot $fixture } catch { $refused = $_.Exception.Message -like '*shader set*' }
    Assert-ManualEntry ($refused -and (Get-FileHash -LiteralPath $localExe).Hash -eq $oldExe) 'An incomplete stage may not replace the installed executable.'
    Set-Content -LiteralPath (Join-Path $stage $shader) -Value 'new shader' -Encoding Ascii
    Publish-IsekaiStagedRelease -ProjectRoot $fixture
    Assert-ManualEntry ((Get-FileHash -LiteralPath $localExe).Hash -eq (Get-FileHash -LiteralPath $stagedExe).Hash -and
        (Get-Content -LiteralPath (Join-Path $installed $shader)) -ceq 'new shader') 'A complete stage must publish the executable and shaders together.'
    "Siege manual entry: $checks launch-contract checks. No game or scene executed."
} finally {
    Clear-IsekaiLaunchOverrides -Mode Observation
    foreach ($key in $prior.Keys) { [Environment]::SetEnvironmentVariable($key,$prior[$key],'Process') }
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        $owned = (Resolve-Path -LiteralPath $fixture).Path
        if ((Split-Path -Parent $owned) -eq $temp.TrimEnd('\','/') -and (Split-Path -Leaf $owned) -match '^isekai-siege-entry-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $owned -Recurse -Force
        }
    }
}

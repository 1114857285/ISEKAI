$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
. (Join-Path $root 'Tools\IsekaiLaunchEnvironment.ps1')

$cases = [ordered]@{
    DX12_ISEKAI_SIEGE_PRACTICE = '7'
    DX12_ISEKAI_SCENE_PREVIEW = 'GreenfallLegacy'
    DX12_ISEKAI_IVG_LEGION_DIAGNOSTIC = '1'
    DX12_ISEKAI_IVG_COMPARE_MODEL = 'D:\fixture with spaces\extra-building.glb'
    DX12_ISEKAI_IVG_COMPARE_ARCHIVE = 'D:\fixture with spaces\extra-building.ivg'
    DX12_AI_NATIVE_CONSTRUCTION_HOST = '1'
    DX12_AI_NATIVE_TEST_WORLD = '1'
    DX12_AI_BRIDGE = '1'
    DX12_AI_BRIDGE_COMMANDS = '1'
    DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY = '1'
    DX12_GAMEPLAY_DEMO = '1'
    DX12_PHYSICS_BACKEND = 'Jolt'
    DX12_ISEKAI_SESSION_SAVE = '1'
    DX12_ISEKAI_SESSION_SAVE_PATH = 'D:\fixture with spaces\save.json'
    DX12_INPUT_BINDINGS_PATH = 'D:\fixture with spaces\keys.ini'
    DX12_GAME_UI_LANGUAGE = 'ja'
    DX12_WINDOW_WIDTH = '1920'
    DX12_WINDOW_HEIGHT = '1200'
    DX12_BORDERLESS_FULLSCREEN = '0'
    ISEKAI_LAUNCH_TEST_KEEP = 'inherit ordinary environment'
}
$original = @{}
foreach ($item in (Get-ChildItem Env: | Where-Object Name -Like 'DX12_*')) { $original[$item.Name] = $item.Value }
$original['ISEKAI_LAUNCH_TEST_KEEP'] = [Environment]::GetEnvironmentVariable('ISEKAI_LAUNCH_TEST_KEEP','Process')
function Seed-Fixture {
    $cases.GetEnumerator() | ForEach-Object { [Environment]::SetEnvironmentVariable($_.Key,$_.Value,'Process') }
}
function Assert-Value($name,$expected) {
    if ([Environment]::GetEnvironmentVariable($name,'Process') -cne $expected) { throw "Unexpected launch environment: $name" }
}

# Exercise the actual ordinary launcher, but replace only the external game
# process call. Nothing here opens a window, runs a scene or writes a save.
$planned = New-Object 'System.Collections.Generic.List[object]'
function Get-Process { } # Isolate the running-game guard from the developer's machine.
function Start-Process($FilePath,$WorkingDirectory,$WindowStyle) {
    $planned.Add(@($FilePath,$WorkingDirectory,$WindowStyle))
}
try {
    Seed-Fixture
    & (Join-Path $root 'Tools\Start-IsekaiGame.ps1')
    if ($planned.Count -ne 1 -or $planned[0][0] -ne (Join-Path $root 'x64\Release\ISEKAI.exe') -or
        $planned[0][1] -ne $root -or $planned[0][2] -ne 'Normal') { throw 'Unexpected launcher target or window mode' }
    $removed = @(
        'DX12_ISEKAI_SIEGE_PRACTICE', 'DX12_ISEKAI_SCENE_PREVIEW',
        'DX12_AI_NATIVE_CONSTRUCTION_HOST', 'DX12_AI_NATIVE_TEST_WORLD',
        'DX12_AI_BRIDGE', 'DX12_AI_BRIDGE_COMMANDS', 'DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY',
        'DX12_GAMEPLAY_DEMO', 'DX12_PHYSICS_BACKEND', 'DX12_ISEKAI_IVG_LEGION_DIAGNOSTIC',
        'DX12_ISEKAI_IVG_COMPARE_MODEL', 'DX12_ISEKAI_IVG_COMPARE_ARCHIVE'
    )
    foreach ($name in $removed) { Assert-Value $name $null }
    foreach ($name in $cases.Keys | Where-Object { $_ -notin $removed }) { Assert-Value $name $cases[$name] }

    Seed-Fixture
    Clear-IsekaiLaunchOverrides -Mode Observation
    foreach ($name in $cases.Keys | Where-Object { $_ -like 'DX12_*' }) { Assert-Value $name $null }
    Assert-Value 'ISEKAI_LAUNCH_TEST_KEEP' $cases['ISEKAI_LAUNCH_TEST_KEEP']

    Clear-IsekaiLaunchOverrides -Mode Ordinary
    Assert-Value 'DX12_ISEKAI_SESSION_SAVE' $null
    Assert-Value 'DX12_ISEKAI_SESSION_SAVE_PATH' $null
    $disabled = 'Legacy mixed 1000v1000 is disabled. Use StartGame.cmd observe-legion-perf 1000 for the unchanged battle.'
    $diagnostic = Join-Path $root 'Tools/Start-IsekaiManualObservation.ps1'
    $measurement = Join-Path $root 'Tools/RenderingAudit/Measure-IsekaiVirtualGeometry.ps1'
    $retiredEntries = @({ & $diagnostic -StaticGeometryComparison -StaticGeometryExecutable 'unavailable.exe' -StaticGeometryModel 'unavailable.glb' -StaticGeometryLegion })
    if ($PSVersionTable.PSVersion -ge [version]'7.4') {
        $retiredEntries += { & $measurement -Executable 'unavailable.exe' -Legion }
    }
    foreach ($invoke in $retiredEntries) {
        $failure = $null
        try { & $invoke } catch { $failure = $_.Exception.Message }
        if ($failure -cne $disabled) { throw "Expected explicit rejection before file validation or launch; received: $failure" }
    }
    if ($planned.Count -ne 1) { throw 'A retired mixed entry attempted a launch.' }
    "Retired mixed launch entries rejected before startup: $($retiredEntries.Count)."
    'Ordinary launch target, diagnostic override removal, user preferences, and observation isolation passed. No game started.'
} finally {
    Clear-IsekaiLaunchOverrides -Mode Observation
    foreach ($key in $original.Keys) {
        $value = $original[$key]
        if ($null -eq $value) { $value = [NullString]::Value }
        [Environment]::SetEnvironmentVariable($key,$value,'Process')
    }
}

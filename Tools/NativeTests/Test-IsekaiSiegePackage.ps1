$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$packer = Join-Path $repo 'Tools\PackagePlayable.ps1'
. (Join-Path $repo 'Tools/IsekaiProjectTemp.ps1')
$temp = Get-IsekaiProjectTemp -ProjectRoot $repo -Kind test
$fixture = Join-Path $temp ('isekai-siege-package-' + [guid]::NewGuid().ToString('N'))
$prior = @{}
foreach ($entry in (Get-ChildItem Env: | Where-Object Name -Like 'DX12_*')) { $prior[$entry.Name] = $entry.Value }
$checks = 0
$starts = New-Object 'System.Collections.Generic.List[object]'
$pretendRunning = @()

function Assert-Candidate($condition,[string]$message) {
    if (!$condition) { throw $message }
    ++$script:checks
}
function Get-Process { $pretendRunning }
function Start-Process {
    param($FilePath,$WorkingDirectory,$WindowStyle)
    if ($FilePath -cne (Join-Path $candidate 'ISEKAI.exe') -or $WorkingDirectory -cne $candidate -or $WindowStyle -cne 'Normal') {
        throw 'Expected only the sandbox executable stub.'
    }
    $starts.Add([pscustomobject]@{
        Map=$env:DX12_ISEKAI_SIEGE_TEST_MAP; Scene=$env:DX12_ISEKAI_SCENE_PREVIEW
        Save=$env:DX12_ISEKAI_SESSION_SAVE; Bridge=$env:DX12_AI_BRIDGE; Commands=$env:DX12_AI_BRIDGE_COMMANDS
        Runtime=$env:DX12_AI_RUNTIME; Force=$env:DX12_ISEKAI_CLOUDBREAK_FORCE_RECAP
        Test=$env:DX12_ISEKAI_CLOUDBREAK_DEFENDER_TRIAL; Physics=$env:DX12_PHYSICS_BACKEND
        Terrain=$env:DX12_TERRAIN; Keys=$env:DX12_INPUT_BINDINGS_PATH
    })
}

try {
    foreach ($relative in @('x64\Release','Res\Levels','Res\Terrain')) {
        $null = New-Item -ItemType Directory -Path (Join-Path $fixture $relative) -Force
    }
    $release = Join-Path $fixture 'x64\Release'
    foreach ($stub in @('Codes.exe','UnitTests.exe','terrain_vs.cso')) {
        $null = New-Item -ItemType File -Path (Join-Path $release $stub) -Value "fixture $stub"
    }
    $null = New-Item -ItemType File -Path (Join-Path $fixture 'Res\Levels\IsekaiSandbox_MVP.dxlevel') -Value 'fixture level'
    $null = New-Item -ItemType File -Path (Join-Path $fixture 'Res\terrain_ps.hlsl') -Value 'fixture shader source'
    $profile = Join-Path $fixture 'review.json'
    $null = New-Item -ItemType File -Path $profile -Value '{"launchMode":"siegeArena","packageName":"ignored","outputRoot":"ignored","requiredDirectories":["Res/Terrain"],"extraDirectories":["Res/Campaign"]}'
    $out = Join-Path $fixture 'out with space'
    $candidate = Join-Path $out 'Review candidate'
    $invoke = @{ProjectRoot=$fixture; Profile='review.json'; OutputRoot=$out; PackageName='Review candidate'}
    $rejected = $false
    try { & $packer @invoke } catch { $rejected = $_.Exception.Message -like '*Codes.exe is never a fallback*' }
    Assert-Candidate ($rejected -and !(Test-Path -LiteralPath $out)) 'Stale legacy executable is not sufficient for a package.'

    $src = Join-Path $release 'ISEKAI.exe'
    $null = New-Item -ItemType File -Path $src -Value 'current fixture executable'
    $pointerText = "version https://git-lfs.github.com/spec/v1`noid sha256:$('a' * 64)`nsize 17248`n"
    $unhydrated = Join-Path $fixture 'Res\Terrain\mistbank-collision.glb'
    $null = New-Item -ItemType File -Path $unhydrated -Value $pointerText
    $rejected = $false
    try { & $packer @invoke } catch { $rejected = $_.Exception.Message -match 'Git LFS.*mistbank-collision\.glb' }
    Assert-Candidate ($rejected -and !(Test-Path -LiteralPath $candidate)) 'A raw checkout successfully packed an LFS pointer as city art.'
    Remove-Item -LiteralPath $unhydrated
    $shaderSource = Join-Path $fixture 'Res\terrain_ps.hlsl'
    Set-Content -LiteralPath $shaderSource -Value $pointerText -Encoding Ascii
    $rejected = $false
    try { & $packer @invoke -DryRun } catch { $rejected = $_.Exception.Message -match 'Git LFS.*terrain_ps\.hlsl' }
    Assert-Candidate ($rejected -and !(Test-Path -LiteralPath $candidate)) 'Preflight missed a selected file outside a required directory.'
    Set-Content -LiteralPath $shaderSource -Value 'fixture shader source' -Encoding Ascii
    $missingRuntime = Join-Path $fixture 'missing redistributable'
    $rejected = $false
    try { & $packer @invoke -VcRedistRoot $missingRuntime -DryRun } catch {
        $rejected = $_.Exception.Message -like '*Missing x64 VC145 Redistributable file*'
    }
    Assert-Candidate ($rejected -and !(Test-Path -LiteralPath $candidate)) 'Dry-run approved a missing VC145 runtime.'
    $fakeRuntime = Join-Path $fixture 'bad redistributable'
    $badCrt = New-Item -ItemType Directory -Path (Join-Path $fakeRuntime 'x64\Microsoft.VC145.CRT') -Force
    foreach ($name in @('msvcp140.dll','msvcp140_2.dll','vcruntime140.dll','vcruntime140_1.dll')) {
        Set-Content -LiteralPath (Join-Path $badCrt.FullName $name) -Value 'not a DLL' -Encoding ASCII
    }
    $rejected = $false
    try { & $packer @invoke -VcRedistRoot $fakeRuntime } catch {
        $rejected = $_.Exception.Message -like '*not an x64 PE*'
    }
    Assert-Candidate ($rejected -and !(Test-Path -LiteralPath $candidate)) 'Wrong architecture/payload was accepted.'
    Set-Content -LiteralPath (Join-Path $release 'vcruntime140.dll') -Value 'not the developer redistributable' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $release 'vcruntime140d.dll') -Value 'do not ship debug CRT' -Encoding ASCII
    & $packer @invoke
    $receipt = Get-Content -Raw -LiteralPath (Join-Path $candidate 'package_manifest.json') | ConvertFrom-Json
    Assert-Candidate ($receipt.executable -ceq 'ISEKAI.exe' -and $receipt.launchMode -ceq 'siegeArena') 'Wrong executable or launcher mode.'
    Assert-Candidate ($receipt.executableSha256 -ceq (Get-FileHash -LiteralPath $src).Hash) 'Wrong source identity in package receipt.'
    Assert-Candidate ((Get-FileHash -LiteralPath (Join-Path $candidate 'ISEKAI.exe')).Hash -ceq $receipt.executableSha256) 'Packed executable differs.'
    Assert-Candidate ($receipt.vcRuntime.family -ceq 'Microsoft.VC145.CRT' -and
        $receipt.vcRuntime.deployment -ceq 'appLocal' -and $receipt.vcRuntime.platform -ceq 'x64') 'Missing app-local CRT identity.'
    foreach ($name in @('msvcp140.dll','msvcp140_2.dll','vcruntime140.dll','vcruntime140_1.dll')) {
        $crtEntry = @($receipt.vcRuntime.files | Where-Object name -eq $name)
        $dll = Join-Path $candidate $name
        Assert-Candidate ($crtEntry.Count -eq 1 -and (Get-FileHash -LiteralPath $dll).Hash -ceq $crtEntry[0].sha256 -and
            (Get-AuthenticodeSignature -LiteralPath $dll).Status -eq 'Valid') "Missing or incorrect official DLL: $name."
    }
    Assert-Candidate (!(Test-Path -LiteralPath (Join-Path $candidate 'vcruntime140d.dll'))) 'Debug CRT leaked into the package.'
    Assert-Candidate (@(Get-ChildItem -LiteralPath $candidate -Filter '*.exe').Count -eq 1) 'A stale or test executable was published.'
    Assert-Candidate ((Test-Path -LiteralPath (Join-Path $candidate 'Res\terrain_ps.hlsl')) -and (Test-Path -LiteralPath (Join-Path $candidate 'terrain_vs.cso'))) 'Missing fallback or compiled shader.'
    Assert-Candidate ((Get-Content -Raw -LiteralPath (Join-Path $candidate 'run_city.bat')) -like '*-Map city*') 'City shortcut does not open the ordinary menu.'
    Assert-Candidate ((Get-Content -Raw -LiteralPath (Join-Path $candidate 'run_game.bat')) -like '*-Map castle*') 'Default shortcut does not select Highridge.'
    Assert-Candidate (!(Test-Path -LiteralPath (Join-Path $candidate 'Res\Campaign'))) 'Ordinary checkout must not invent an absent campaign overlay.'
    $campaign = New-Item -ItemType Directory -Path (Join-Path $fixture 'Res\Campaign')
    $null = New-Item -ItemType File -Path (Join-Path $campaign.FullName 'atlas-test.bin') -Value 'campaign overlay fixture'
    $overlay = Join-Path $out 'Overlay candidate'
    $withOverlay = $invoke.Clone()
    $withOverlay['PackageName'] = 'Overlay candidate'
    & $packer @withOverlay
    Assert-Candidate ((Test-Path -LiteralPath (Join-Path $overlay 'Res\Campaign\atlas-test.bin'))) 'Existing campaign overlay must still be included.'
    $rejected = $false
    try { & $packer @invoke } catch { $rejected = $_.Exception.Message -like '*fresh output directory*' }
    Assert-Candidate $rejected 'Existing snapshot can silently retain old artifacts.'
    $null = New-Item -ItemType File -Path $unhydrated -Value $pointerText
    $rejected = $false
    try { & $packer @invoke -Clean } catch { $rejected = $_.Exception.Message -match 'Git LFS.*mistbank-collision\.glb' }
    Assert-Candidate ($rejected -and (Get-FileHash -LiteralPath (Join-Path $candidate 'ISEKAI.exe')).Hash -ceq $receipt.executableSha256) 'Invalid source removed the previously valid review copy.'
    Remove-Item -LiteralPath $unhydrated
    $rejected = $false
    try { & $packer @invoke -Clean -VcRedistRoot $missingRuntime } catch {
        $rejected = $_.Exception.Message -like '*Missing x64 VC145 Redistributable file*'
    }
    Assert-Candidate ($rejected -and (Get-FileHash -LiteralPath (Join-Path $candidate 'ISEKAI.exe')).Hash -ceq $receipt.executableSha256) 'Missing CRT removed the previous review copy.'

    $launcher = Join-Path $candidate 'Tools\Start-IsekaiPackagedSiege.ps1'
    foreach ($map in @('castle','CiTy')) {
        $env:DX12_PHYSICS_BACKEND = 'Jolt'
        $env:DX12_TERRAIN = '0'
        $env:DX12_ISEKAI_CLOUDBREAK_FORCE_RECAP = '1'
        $env:DX12_ISEKAI_CLOUDBREAK_DEFENDER_TRIAL = '1'
        $env:DX12_AI_BRIDGE_COMMANDS = '1'
        $env:DX12_ISEKAI_SESSION_SAVE = '1'
        & $launcher -Map $map
        $picked = $starts[$starts.Count-1]
        Assert-Candidate ($picked.Map -ceq $map.ToLowerInvariant() -and $picked.Scene -ceq 'siege-arena') 'Did not use the native arena entry contract.'
        Assert-Candidate ($picked.Save -ceq '0' -and $picked.Runtime -ceq '0' -and $picked.Commands -ceq '0' -and $picked.Bridge -ceq '0') 'Opened a save or action bridge.'
        Assert-Candidate (!$picked.Force -and !$picked.Test -and !$picked.Physics -and !$picked.Terrain) 'Inherited a diagnostic override.'
        Assert-Candidate ($picked.Keys -ceq (Join-Path $candidate '.local\input_bindings.ini')) 'Packaged game can modify ordinary input settings.'
    }
    $preview = Join-Path $fixture 'unrelated map worktree\ISEKAI.exe'
    $pretendRunning = @([pscustomobject]@{ Id=73; Path=$preview })
    & $launcher -Map city
    Assert-Candidate ($starts.Count -eq 3 -and $starts[2].Map -ceq 'city' -and
        $starts[2].Save -ceq '0' -and $starts[2].Commands -ceq '0') 'Another worktree incorrectly blocked or redirected the isolated arena.'
    $exeInUse = Join-Path $candidate 'ISEKAI.exe'
    $pretendRunning += [pscustomobject]@{ Id=42; Path=$exeInUse.ToLowerInvariant() }
    $rejected = $false
    try { & $launcher -Map city } catch {
        $message = $_.Exception.Message
        $rejected = $message -like '*Another game is running*PID 42:*' -and
            $message.Contains($exeInUse) -and !$message.Contains('PID 73')
    }
    Assert-Candidate ($rejected -and $starts.Count -eq 3) 'Same package duplicate was not rejected by its exact path.'
    $pretendRunning = @()
    $dll = Join-Path $candidate 'vcruntime140_1.dll'
    $dllBackup = Join-Path $fixture 'vcruntime140_1.dll'
    Move-Item -LiteralPath $dll -Destination $dllBackup
    $rejected = $false
    try { & $launcher } catch { $rejected = $_.Exception.Message -like '*Missing packaged x64 VC145 runtime file: vcruntime140_1.dll*' }
    Assert-Candidate ($rejected -and $starts.Count -eq 3) 'Launcher relied on this PC having a system CRT.'
    Set-Content -LiteralPath $dll -Value 'tampered runtime fixture' -Encoding ASCII
    $rejected = $false
    try { & $launcher -Map city } catch { $rejected = $_.Exception.Message -like '*runtime file does not match: vcruntime140_1.dll*' }
    Assert-Candidate ($rejected -and $starts.Count -eq 3) 'Launcher accepted a tampered runtime.'
    Copy-Item -LiteralPath $dllBackup -Destination $dll -Force
    $manifestPath = Join-Path $candidate 'package_manifest.json'
    $keptRuntime = $receipt.vcRuntime.files
    $receipt.vcRuntime.files = @($keptRuntime | Where-Object name -ne 'vcruntime140_1.dll')
    $receipt | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    $rejected = $false
    try { & $launcher } catch { $rejected = $_.Exception.Message -like '*Missing packaged x64 VC145 runtime receipt for vcruntime140_1.dll*' }
    Assert-Candidate ($rejected -and $starts.Count -eq 3) 'Launcher accepted a receipt that silently omitted a required DLL.'
    $receipt.vcRuntime.files = $keptRuntime
    $receipt | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    Add-Content -LiteralPath (Join-Path $candidate 'ISEKAI.exe') -Value 'tampered fixture'
    $rejected = $false
    try { & $launcher } catch { $rejected = $_.Exception.Message -like '*no older program was opened*' }
    Assert-Candidate ($rejected -and $starts.Count -eq 3) 'Tampered executable was accepted.'
    "Siege package: $checks staging and launch checks. No game or native scene executed."
} finally {
    . (Join-Path $repo 'Tools\IsekaiLaunchEnvironment.ps1')
    Clear-IsekaiLaunchOverrides -Mode Observation
    foreach ($key in $prior.Keys) { [Environment]::SetEnvironmentVariable($key,$prior[$key],'Process') }
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        $owned = (Resolve-Path -LiteralPath $fixture).Path
        if ((Split-Path -Parent $owned) -eq $temp.TrimEnd('\','/') -and (Split-Path -Leaf $owned) -match '^isekai-siege-package-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $owned -Recurse -Force
        }
    }
}

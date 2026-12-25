param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [string]$Platform = "x64",

    [string]$Solution = "Codes.sln",

    # A running review build may be locked by a human player. An isolated
    # output gets its own link product; the normal compiler and SDK guard run.
    [string]$OutputDirectory,

    # A timing-only isolated candidate does not need a duplicate linker PDB.
    [switch]$NoIsolatedLinkSymbols,

    # Storage-limited diagnostics can use ordinary LTCG without retaining
    # the shared incremental .iobj/.ipdb cache. Keep the default unchanged.
    [switch]$NoIsolatedLinkCache,

    [switch]$ReviewGreenfall,
    [switch]$ReviewSnowfallValley,
    [switch]$ReviewWildForest,

    # Explicit StartGame build: stage on the project drive before publishing.
    [switch]$ProjectStorageOnly
)

$ErrorActionPreference = "Stop"

$msbuildCandidates = @(
    "D:\Program Files\Microsoft Visual Studio\2026\MSBuild\Current\Bin\MSBuild.exe",
    "D:\Program Files\Microsoft Visual Studio\2026\MSBuild\Current\Bin\amd64\MSBuild.exe",
    "${env:ProgramFiles}\Microsoft Visual Studio\2026\MSBuild\Current\Bin\MSBuild.exe",
    "${env:ProgramFiles}\Microsoft Visual Studio\2026\MSBuild\Current\Bin\amd64\MSBuild.exe"
)

$msbuild = $msbuildCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $msbuild) {
    throw "MSBuild.exe not found. Open Developer PowerShell or update Tools/BuildShort.ps1."
}

$logPath = Join-Path (Get-Location) "msbuild_short.log"
$outArgs = @()
$reviewCount=@($ReviewGreenfall,$ReviewSnowfallValley,$ReviewWildForest).Where({$_}).Count
if ($reviewCount -gt 1) {
    throw 'Run one distinct map review per isolated output.'
}
if ($reviewCount -eq 1) {
    if (!$OutputDirectory -or $Configuration -ne 'Release' -or $Platform -ne 'x64') {
        throw 'Map review requires an isolated x64 Release output.'
    }
    if($ReviewGreenfall){$outArgs += '/p:IsekaiGreenfallReviewBuild=true'}
    if($ReviewSnowfallValley){$outArgs += '/p:IsekaiSnowfallValleyReviewBuild=true'}
    if($ReviewWildForest){$outArgs += '/p:IsekaiWildForestReviewBuild=true'}
}
if ($OutputDirectory) {
    $outPath = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\','/')
    if ([IO.Path]::GetPathRoot($outPath) -ieq 'C:\') { throw 'Put project build outputs on the project drive, not C:.' }
    $ordinaryPath = [IO.Path]::GetFullPath((Join-Path (Get-Location) 'x64/Release'))
    if ($reviewCount -eq 1 -and $outPath.Equals($ordinaryPath,[StringComparison]::OrdinalIgnoreCase)) {
        throw 'The unaccepted candidate may not replace the ordinary Release.'
    }
    $outArgs += "/p:OutDir=$outPath/"
    $outFolder = New-Item -ItemType Directory -Path $outPath -Force
    $logPath = Join-Path $outFolder.FullName "msbuild_short.log"
}
$storageArgs = @()
$stage = $null
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$normalSolution = Join-Path $repoRoot 'Codes.sln'
$solutionPath = if ([IO.Path]::IsPathRooted($Solution)) { $Solution } else { Join-Path (Get-Location) $Solution }
$resolvedSolution = [IO.Path]::GetFullPath($solutionPath)
$ordinaryRelease = !$PSBoundParameters['OutputDirectory'] -and $Configuration -eq 'Release' -and $Platform -eq 'x64' -and
    $resolvedSolution.Equals($normalSolution,[StringComparison]::OrdinalIgnoreCase)
if ($NoIsolatedLinkCache -and !$NoIsolatedLinkSymbols) {
    throw 'NoIsolatedLinkCache requires NoIsolatedLinkSymbols and its isolated output guard.'
}
if ($NoIsolatedLinkSymbols) {
    $projectWork = [IO.Path]::GetFullPath((Join-Path $repoRoot '.codex-work')).TrimEnd('\','/') + '\'
    if (!$OutputDirectory -or !$outPath.StartsWith($projectWork,[StringComparison]::OrdinalIgnoreCase) -or
        $Configuration -ne 'Release' -or $Platform -ne 'x64' -or !$resolvedSolution.Equals($normalSolution,[StringComparison]::OrdinalIgnoreCase)) {
        throw 'NoIsolatedLinkSymbols requires an isolated project .codex-work Release x64 output.'
    }
    for ($directory = $outPath; $directory.StartsWith($projectWork.TrimEnd('\'),[StringComparison]::OrdinalIgnoreCase); $directory = [IO.Path]::GetDirectoryName($directory)) {
        if ((Get-Item -LiteralPath $directory -Force).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
            throw "NoIsolatedLinkSymbols does not allow a reparse build output: $directory"
        }
    }
    $outArgs += '/p:IsekaiNoIsolatedLinkSymbols=true'
    if ($NoIsolatedLinkCache) { $outArgs += '/p:IsekaiNoIsolatedLinkCache=true' }
    $outArgs += ('/p:ForceImportAfterCppTargets=' + (Join-Path $PSScriptRoot 'IsekaiOrdinaryBuildStorage.targets'))
}
if ($ProjectStorageOnly -and !$ordinaryRelease) {
    throw 'ProjectStorageOnly is for the ordinary repository Release x64 and does not select a review build.'
}
if ($ordinaryRelease) {
    $workspaceDrive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($repoRoot))
    . (Join-Path $PSScriptRoot 'IsekaiOrdinaryBuildStorage.ps1')
    $Solution = $resolvedSolution
    Assert-IsekaiOrdinaryBuildSpace -WorkspaceFreeBytes $workspaceDrive.AvailableFreeSpace
    if ($ProjectStorageOnly) {
        $stage = Join-Path $repoRoot 'x64/StartGameBuildStage'
        $stageDir = New-Item -ItemType Directory -Path $stage -Force
        if ($stageDir.Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) { throw 'Release staging must not be a reparse point.' }
        # Keep MSBuild's existing native IntDir. A prior review build may have newer .obj files.
        $pdbImport = Join-Path $PSScriptRoot 'IsekaiOrdinaryBuildStorage.targets'
        $storageArgs += @(Get-IsekaiOrdinaryReleaseTargetArguments -ProjectRoot $repoRoot -StageDirectory $stage)
        $storageArgs += "/p:ForceImportAfterCppTargets=$pdbImport"
        $storageArgs += "/p:IsekaiOrdinarySymbolsDir=$stage/"
        $storageArgs += "/p:IsekaiAlwaysRelinkStaged=true"
        Write-Output "[ISEKAI] Building in $stage; the installed Release stays untouched on build failure."
    } else {
        $storageArgs += @(Get-IsekaiOrdinaryReleaseTargetArguments -ProjectRoot $repoRoot)
        Write-Output "Ordinary Release target (map review disabled): $repoRoot\x64\Release\ISEKAI.exe"
    }
}
. (Join-Path $PSScriptRoot 'IsekaiProjectTemp.ps1')
$buildTemp = Get-IsekaiProjectTemp -ProjectRoot $repoRoot -Kind build
$priorTemp = $env:TEMP
$priorTmp = $env:TMP
$priorTmpDir = $env:TMPDIR
$originalPsModulePath = $env:PSModulePath
$windowsPowerShellModulePaths = @(
    (Join-Path $env:USERPROFILE "Documents\WindowsPowerShell\Modules"),
    (Join-Path $env:ProgramFiles "WindowsPowerShell\Modules"),
    (Join-Path $env:SystemRoot "System32\WindowsPowerShell\v1.0\Modules")
) | Where-Object { Test-Path -LiteralPath $_ }
$existingModulePaths = @($originalPsModulePath -split ";" | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
$env:PSModulePath = (@($windowsPowerShellModulePaths) + $existingModulePaths | Select-Object -Unique) -join ";"
try {
    $env:TEMP = $buildTemp
    $env:TMP = $buildTemp
    $env:TMPDIR = $buildTemp
    # The immutable AI Native Build Guard intentionally launches Windows
    # PowerShell. Some callers (notably a pwsh-based Codex runtime) prepend
    # PowerShell 7-only module roots, which can prevent Windows PowerShell from
    # auto-loading Microsoft.PowerShell.Utility/Get-FileHash. Keep the guard
    # unchanged and give its child process the native module roots first.
    & $msbuild $Solution /m /nr:false /p:Configuration=$Configuration /p:Platform=$Platform /v:minimal /nologo @outArgs @storageArgs *> $logPath
    $exitCode = $LASTEXITCODE
}
finally {
    $env:TEMP = $priorTemp
    $env:TMP = $priorTmp
    $env:TMPDIR = $priorTmpDir
    $env:PSModulePath = $originalPsModulePath
}

$important = Select-String -LiteralPath $logPath -Pattern "error |fatal error|warning C|Build FAILED|Build succeeded|生成失败|生成成功|ExceptionCode\s*=|ExceptionInformation\[\s*2\s*\]" -CaseSensitive:$false
if ($ProjectStorageOnly -and $exitCode -eq 0 -and ($important | Where-Object Line -Match 'ExceptionCode\s*=' | Select-Object -First 1)) {
    # The native linker has returned success after an in-page/disk-full fault
    # on this workstation. Do not hand that executable to the player.
    Write-Output '[ISEKAI] A native compiler/linker fault was logged; refusing to launch this build.'
    $exitCode = 1
}
if ($stage -and $exitCode -eq 0) {
    try {
        . (Join-Path $PSScriptRoot 'IsekaiLaunchEnvironment.ps1')
        Assert-IsekaiLaunchAvailable -Executable (Join-Path $repoRoot 'x64/Release/ISEKAI.exe')
        Publish-IsekaiStagedRelease -ProjectRoot $repoRoot
    } catch {
        Write-Output ("[ISEKAI] Could not install the staged Release: {0}" -f $_.Exception.Message)
        $exitCode = 1
    }
}

Write-Output ("Build command: {0} {1} {2}|{3}" -f $msbuild, $Solution, $Configuration, $Platform)
Write-Output ("Exit code: {0}" -f $exitCode)
Write-Output ("Log: {0}" -f $logPath)

if ($important) {
    Write-Output ""
    Write-Output "Important lines:"
    $important | Select-Object -First 80 | ForEach-Object {
        Write-Output ("{0}: {1}" -f $_.LineNumber, $_.Line.Trim())
    }
}

exit $exitCode

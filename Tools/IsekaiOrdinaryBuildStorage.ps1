# Storage policy for the repository's ordinary VS 2026 x64 Release only.
# Does not choose a game binary, start a process, or touch review outputs.
function Assert-IsekaiOrdinaryBuildSpace {
    param([Parameter(Mandatory)][long]$WorkspaceFreeBytes)

    if ($WorkspaceFreeBytes -lt 512MB) {
        throw 'Free at least 512 MiB on the project drive before building. The installed Release was not touched.'
    }
}

function Get-IsekaiOrdinaryReleaseTargetArguments {
    param([Parameter(Mandatory)][string]$ProjectRoot,[string]$StageDirectory)

    # MSBuild imports environment variables as properties. Use global
    # properties so a map-review shell cannot redirect the ordinary Release
    # output or silently enable a candidate scene in it.
    $release = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'x64\Release'))
    if ($StageDirectory) {
        $stage = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'x64\StartGameBuildStage'))
        if ([IO.Path]::GetFullPath($StageDirectory) -ine $stage) { throw 'Unexpected ordinary Release staging path.' }
        $release = $stage
    }
    "/p:OutDir=$release/"
    '/p:TargetName=ISEKAI'
    '/p:TargetExt=.exe'
    '/p:IsekaiGreenfallReviewBuild=false'
    '/p:IsekaiSnowfallValleyReviewBuild=false'
    '/p:IsekaiWildForestReviewBuild=false'
}

function Publish-IsekaiStagedRelease {
    param([Parameter(Mandatory)][string]$ProjectRoot)

    $stage = Get-Item -LiteralPath (Join-Path $ProjectRoot 'x64/StartGameBuildStage') -ErrorAction Stop
    $release = New-Item -ItemType Directory -Path (Join-Path $ProjectRoot 'x64/Release') -Force -ErrorAction Stop
    if (($stage.Attributes -bor $release.Attributes -bor $stage.Parent.Attributes) -band [IO.FileAttributes]::ReparsePoint) {
        throw 'Release directories must not be reparse points.'
    }
    $exe = Get-Item -LiteralPath (Join-Path $stage.FullName 'ISEKAI.exe') -ErrorAction Stop
    $shaders = @(Get-ChildItem -LiteralPath $stage.FullName -File -Filter '*.cso')
    if (!$shaders.Count -or @(Get-ChildItem -LiteralPath $release.FullName -File -Filter '*.cso' |
            Where-Object { $_.Name -notin $shaders.Name }).Count) { throw 'Staging does not contain the installed shader set.' }
    $runtimePath = 'Streamline/2.9.0'
    $runtimeSource = Join-Path $stage.FullName $runtimePath
    $runtimeSources = @()
    if (Test-Path -LiteralPath $runtimeSource -PathType Container) {
        foreach ($parent in @($stage.FullName,$release.FullName)) {
            foreach ($relative in @('Streamline',$runtimePath)) {
                $directory = Join-Path $parent $relative
                if ($parent -eq $release.FullName) { $null = New-Item -ItemType Directory -Path $directory -Force }
                $item = Get-Item -LiteralPath $directory -ErrorAction Stop
                if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    throw "Invalid Streamline directory: $directory"
                }
            }
        }
        $runtimeNames = @('sl.interposer.dll','sl.common.dll','sl.dlss.dll','sl.dlss_d.dll','sl.dlss_g.dll',
            'sl.reflex.dll','sl.pcl.dll','nvngx_dlss.dll','nvngx_dlssd.dll','nvngx_dlssg.dll',
            'Streamline.license.txt','nvngx_dlss.license.txt','reflex.license.txt')
        $runtimeSources = @(foreach ($name in $runtimeNames) {
            Get-Item -LiteralPath (Join-Path $runtimeSource $name) -ErrorAction Stop
        })
    }
    $sources = @($shaders) + $runtimeSources
    $sources += $exe
    $workRoot = New-Item -ItemType Directory -Path (Join-Path $ProjectRoot '.codex-work') -Force -ErrorAction Stop
    if ($workRoot.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Release backup directory must not be a reparse point.' }
    $receipt = New-Item -ItemType Directory -Path (Join-Path $workRoot.FullName ('release-install-' + [Guid]::NewGuid().ToString('N'))) -ErrorAction Stop
    $changed = [Collections.Generic.List[object]]::new()
    # Prepare every copy before touching the installed game; move the EXE last.
    foreach ($source in $sources) {
        if ($source.PSIsContainer -or !$source.Length -or ($source.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Invalid staged file: $($source.Name)"
        }
        $targetDirectory = if ($source.DirectoryName -eq $runtimeSource) { Join-Path $release.FullName $runtimePath }
            else { $release.FullName }
        $target = Join-Path $targetDirectory $source.Name
        $before = Get-Item -LiteralPath $target -ErrorAction SilentlyContinue
        if ($before -and ($before.PSIsContainer -or ($before.Attributes -band [IO.FileAttributes]::ReparsePoint))) {
            throw "Invalid installed file: $($source.Name)"
        }
        if ($before -and (Get-FileHash -LiteralPath $target).Hash -eq (Get-FileHash -LiteralPath $source.FullName).Hash) { continue }
        $prepared = Join-Path $receipt.FullName ($source.Name + '.new')
        Copy-Item -LiteralPath $source.FullName -Destination $prepared -ErrorAction Stop
        $changed.Add(@{Target=$target;New=$prepared;Old=(Join-Path $receipt.FullName ($source.Name + '.old'));HadOld=[bool]$before})
    }
    $installed = [Collections.Generic.List[object]]::new()
    try {
        foreach ($item in $changed) {
            if ($item.HadOld) { [IO.File]::Replace($item.New,$item.Target,$item.Old) }
            else { [IO.File]::Move($item.New,$item.Target) }
            $installed.Add($item)
        }
    } catch {
        $failure = $_
        for ($i=$installed.Count-1; $i -ge 0; --$i) {
            $item = $installed[$i]
            if ($item.HadOld) { [IO.File]::Replace($item.Old,$item.Target,$item.New) }
            else { [IO.File]::Move($item.Target,$item.New) }
        }
        throw $failure
    }
    Write-Output "[ISEKAI] Installed Release: $($exe.Name). Previous changed files: $($receipt.FullName)"
}

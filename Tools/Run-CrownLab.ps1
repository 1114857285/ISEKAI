# AI_NAV_CROWN_FLOW_LAB. Run the deterministic input scripts, then
# export local player-side charts. Scripted camera and timing stay fixed.
[CmdletBinding()]
param(
    [ValidateRange(1,10)][int[]]$Station = @(1,2,3,4,5,6,7,8,9,10),
    [ValidateSet('gpu','gpu60','jolt')][string]$Backend='gpu',
    [ValidateSet('zh','ja','en')][string]$Language='zh',
    [string]$Baseline='',
    [string]$Ffmpeg='',
    [switch]$Film,
    [switch]$NoBuild,
    [switch]$KeepRaw,
    [switch]$TwinShot,
    [switch]$ShorePulse,
    [switch]$IntactWall,
    [switch]$SwapSoils,
    [switch]$ToeCut,
    [string]$PairWith='',
    [ValidateRange(0,4)][int]$CameraView,
    [string]$SideViews='',
    [switch]$OpenPairs,
    [switch]$OpenLatest,
    [switch]$Show
)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
. (Join-Path $PSScriptRoot 'IsekaiProjectTemp.ps1')
$null=Get-IsekaiProjectTemp -ProjectRoot $root -Kind test
$work=Join-Path $root '.codex-work'
$localTool=Join-Path $PSScriptRoot 'Invoke-IsekaiLocalTool.ps1'
$runBench=Join-Path $PSScriptRoot 'Run-CrownBench.ps1'
$destination=Join-Path $work ('crown-lab-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
function Confirm-LabFolder([string]$Folder) {
    $dir=Get-Item -Force -LiteralPath $Folder
    if (!$dir.PSIsContainer -or !$dir.FullName.StartsWith($work+'\',[StringComparison]::OrdinalIgnoreCase)) {
        throw "Use a local comparison folder under $work"
    }
    for ($ancestor=$dir;$ancestor;$ancestor=$ancestor.Parent) {
        if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Redirected folder: $ancestor" }
    }
    return $dir.FullName
}
if ($OpenLatest -or $OpenPairs) {
    $all=Get-ChildItem -LiteralPath $work -Directory -Filter 'crown-lab-*' |
        Where-Object { $_.Name -match '^crown-lab-\d{8}-\d{6}-\d{3}$' -and !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) } |
        Sort-Object -Property Name -Descending
    $pick=$null
    $best=0
    foreach ($run in $all) {
        $folder=Confirm-LabFolder $run.FullName
        if ($OpenPairs) {
            $view=Join-Path $folder 'pairs.html'
            if ((Test-Path -LiteralPath $view -PathType Leaf) -and
                !((Get-Item -LiteralPath $view).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                $pick=$view
                break
            }
            continue
        }
        $entry=Join-Path $folder 'index.html'
        if (!(Test-Path -LiteralPath $entry -PathType Leaf) -or
            ((Get-Item -LiteralPath $entry).Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
        # Prefer all ten films. Preserve older six/nine-course runs and
        # never splice measurements from different builds.
        $movie=$true
        foreach ($k in 1..10) {
            if (!(Test-Path -LiteralPath (Join-Path $folder "station-$k.js") -PathType Leaf)) { break }
            if (!(Test-Path -LiteralPath (Join-Path $folder "station-$k.mp4") -PathType Leaf) -and
                !(Test-Path -LiteralPath (Join-Path $folder "station-$k.film.js") -PathType Leaf)) { $movie=$false }
            $score=2*$k+[int]$movie
            if ($k -in 6,9,10 -and $score -gt $best) {
                $best=$score
                $pick=$entry
            }
        }
        if ($best -eq 21) { break }
    }
    if (!$pick -and $OpenPairs) { throw 'No paired report. Use Run-CrownLab.ps1 -PairWith <recording folder> -Ffmpeg <ffmpeg.exe> first.' }
    if (!$pick) { throw 'No complete lab report. Run Play-Lab.cmd record first.' }
    Write-Host "[lab] $pick"
    if ($Show) { Start-Process -FilePath $pick }
    return
}
if ((Get-Process -Name ISEKAI -ErrorAction SilentlyContinue)) { throw 'A game is already open. No experiment was launched.' }
if ($Station.Count -ne @($Station | Sort-Object -Unique).Count) { throw 'Each selected station must be unique.' }
if ($Baseline) { $Baseline=Confirm-LabFolder $Baseline }
if ($PSBoundParameters.ContainsKey('CameraView') -and (!$Film -or $PairWith)) {
    throw 'Choose a camera for a standalone -Film recording.'
}
function Confirm-LabRecordings([string]$Folder,[int[]]$Ids) {
    $folder=Confirm-LabFolder $Folder
    foreach ($k in $Ids) {
        foreach ($ext in 'json','js','mp4') {
            $part=Join-Path $folder "station-$k.$ext"
            if (!(Test-Path -LiteralPath $part -PathType Leaf) -or
                ((Get-Item -LiteralPath $part).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Missing or redirected recording $part"
            }
        }
    }
    return $folder
}
if ($SideViews) {
    if (!$PairWith) { throw 'Supply the main recordings with -PairWith.' }
    $SideViews=Confirm-LabRecordings $SideViews @(5,8,9)
}
if ($PairWith) {
    if ($SwapSoils -or $Baseline -or $TwinShot -or $PSBoundParameters.ContainsKey('Station')) {
        throw 'PairWith supplies its own station list and controls. Use the same backend as the original.'
    }
    $PairWith=Confirm-LabRecordings $PairWith @(5,8,9,10)
    $Film=$true
    $Station=@(5,10)
    $ToeCut=$true
    $IntactWall=$true
}
if ($Film) {
    if (!$Ffmpeg) {
        $found=Get-Command -Name ffmpeg.exe -CommandType Application -ErrorAction SilentlyContinue
        if ($found) { $Ffmpeg=$found[0].Source }
    }
    if ($Ffmpeg) { $Ffmpeg=(Get-Item -LiteralPath $Ffmpeg).FullName }
    if ($PairWith -and !$Ffmpeg) { throw 'Paired playback requires an MP4 encoder. Pass -Ffmpeg <ffmpeg.exe>.' }
}
# Peak includes one raw capture while encoding and one set of permanent
# artifacts per station. Retaining raw streams pays that cost for every run.
# 450 frames x 128² x 48 B = 337.5 MiB of fields before airborne
# tracks and film. The bank run also includes up to seven pre-flood seconds.
$raw=if ($Film) {470} else {405}
$archive=if ($Film) { if ($Ffmpeg) {105} else {185} } else {75}
$inFlight=if ($KeepRaw) { $Station.Count } else { 1 }
if ($ShorePulse -and 2 -in $Station) {
    $raw=[int][Math]::Ceiling($raw*38/15)
    $archive=[int][Math]::Ceiling($archive*38/15)
} elseif (10 -in $Station) {
    $raw=[int][Math]::Ceiling($raw*$(if($ToeCut){23}else{16})/15)
}
if ([IO.DriveInfo]::new([IO.Path]::GetPathRoot($root)).AvailableFreeSpace -lt (180+$raw*$inFlight+$archive*$Station.Count)*1MB) {
    throw "Insufficient project-drive space for $($Station.Count) recordings. Run selected stations, or use a smaller recording mode."
}
& $localTool -Program python -Arguments @('-c','import numpy')
if ($LASTEXITCODE) { throw 'Python with NumPy is required for the offline report.' }
if (!$NoBuild) {
    & (Join-Path $PSScriptRoot 'BuildShort.ps1') -Configuration Release -Platform x64 -OutputDirectory (Join-Path $root 'x64\Test')
    if ($LASTEXITCODE) { throw 'Release test build failed.' }
}
if (Test-Path -LiteralPath $destination) { throw "Output exists: $destination" }
$null=New-Item -ItemType Directory -Path $destination
$destination=Confirm-LabFolder $destination
$duration=@(0,15,12,13,13,14,14,12,10,12,16)
if ($ToeCut) { $duration[10]+=7 }
if ($ShorePulse) { $duration[2]=38 }
$camera=@(0,2,0,1,3,4,4,4,4,4,4)
$argv=@('-X','utf8','Tools/CrownFlow.py','--out',$destination,'--backend',$Backend)
if ($Baseline) { $argv+=@('--baseline',$Baseline) }
if ($Film -and $Ffmpeg) { $argv+=@('--ffmpeg',$Ffmpeg) }
$index=Join-Path $destination 'index.html'
foreach ($id in $Station) {
    Write-Host "[lab] station $id  |  $($duration[$id]) s  |  $Backend"
    $flags=@{
        DX12_CROWN_LAB="$id"; DX12_CROWN_LAB_RECORD='1'
        DX12_GAME_UI_LANGUAGE=$Language
        DX12_CROWN_LAB_VIEW='0'; DX12_CROWN_LAB_INK='1'
    }
    $flags.DX12_CROWN_LAB_TWIN=if ($TwinShot -and $id -eq 9) { '1' } else { '0' }
    $flags.DX12_CROWN_LAB_SHORE=if ($ShorePulse -and $id -eq 2) { '1' } else { '0' }
    $flags.DX12_CROWN_LAB_INTACT=if ($IntactWall -and $id -eq 5) { '1' } else { '0' }
    $flags.DX12_CROWN_LAB_SWAP_SOILS=if ($SwapSoils -and $id -eq 10) { '1' } else { '0' }
    $flags.DX12_CROWN_LAB_TOE_CUT=if ($ToeCut -and $id -eq 10) { '1' } else { '0' }
    if ($Film) {
        $flags.DX12_CROWN_LAB_FILM='1'
        $flags.DX12_CROWN_LAB_VIEW=if ($PSBoundParameters.ContainsKey('CameraView')) {
            [string]$CameraView
        } else { [string]$camera[$id] }
        $flags.DX12_CROWN_LAB_INK='0'
    }
    $log=& $runBench -Backend $Backend -Seconds $duration[$id] -PassTiming 23 -Env $flags -PassThru
    if (!$log -or !(Test-Path -LiteralPath $log -PathType Leaf)) { throw "No complete recording at station $id" }
    # Process one station at a time. Keep earlier playbacks if a later run fails.
    & $localTool -Program python -Arguments ($argv+@('--append-station',"$id",'--logs',$log))
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath $index -PathType Leaf)) { throw "Export failed. Original captures are retained in $work\shots" }
    if (!$KeepRaw) {
        $shots=Confirm-LabFolder (Join-Path $work 'shots')
        $data=Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $destination "station-$id.json") | ConvertFrom-Json
        if ($data.station -ne $id -or $data.stats.missed -or $data.stats.gaps -or
            $data.frames.Count -ne 30*$duration[$id] -or
            !(Test-Path -LiteralPath (Join-Path $destination "station-$id.js"))) { continue }
        foreach ($p in @($data.raw,$data.clip)) {
            if (!$p) { continue }
            $name=[IO.Path]::GetFileName($p)
            if ($name -notmatch '^crown-(flow-\d+-\d+-\d+\.bin|film-\d+-\d+\.clf)$') { throw "Unexpected capture: $name" }
            $file=Get-Item -LiteralPath (Join-Path $shots $name)
            if ($file.DirectoryName -ne $shots -or $file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe intermediate file' }
            Remove-Item -LiteralPath $file.FullName
        }
    }
}
if ($PairWith) {
    $pairArgs=@((Join-Path $PSScriptRoot 'CrownFlowPairs.py'),$PairWith,$destination)
    if ($SideViews) { $pairArgs+=@('--side-views',$SideViews) }
    & $localTool -Program python -Arguments $pairArgs
    $index=Join-Path $destination 'pairs.html'
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath $index -PathType Leaf)) { throw "Could not match the two recording sets. Controls kept in $destination" }
}
Write-Host "[lab] $index"
if ($Show) { Start-Process -FilePath $index }

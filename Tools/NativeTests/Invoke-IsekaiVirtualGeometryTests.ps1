[CmdletBinding()]
param(
    [string[]] $InputGlb = @(),
    [string[]] $UeReferenceArchive = @(),
    [string] $IndexedArchive,
    [string] $IndexedArchiveSource,
    [string] $ReceiverAuditLog,
    [switch] $PlacementOnly
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $repo 'Tools/IsekaiProjectTemp.ps1')
$temp = Get-IsekaiProjectTemp -ProjectRoot $repo -Kind test
$work = Join-Path $temp ('geometry-clusters-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$env:TEMP = $temp
$env:TMP = $temp
$env:TMPDIR = $temp
$vs = 'D:/Program Files/Microsoft Visual Studio/2026'
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

function Resolve-TestInputs([string[]] $paths) {
    foreach ($sourcePath in $paths) {
        $item = Get-Item -LiteralPath $sourcePath
        if ($item.PSIsContainer -or !$item.FullName.StartsWith("$repo\",[StringComparison]::OrdinalIgnoreCase)) {
            throw "Input is outside the project: $sourcePath"
        }
        $item.FullName
    }
}
function Build-Checker([string] $name, [string] $cpp, [string[]] $sources = @()) {
    $compilerArgs = @('/nologo','/std:c++20','/EHsc','/O2','/utf-8','/W3','/WX',
        '/DNOMINMAX','/D_CRT_SECURE_NO_WARNINGS',"/Fo$work/","/Fe$work/$name.exe",(Join-Path $PSScriptRoot $cpp)) + $sources
    & cl.exe @compilerArgs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$name compile failed: $LASTEXITCODE" }
    return (Join-Path $work "$name.exe")
}

Write-Host 'Offline native archive and geometry checks only. No game/rendering/physics run.'
$placement = Build-Checker 'placement-slots' 'IsekaiVirtualGeometryPlacementTests.cpp'
& $placement
if ($LASTEXITCODE -ne 0 -or $PlacementOnly) { exit $LASTEXITCODE }
$own = Build-Checker 'own-clusters' 'Verify-IsekaiVirtualGeometryClusters.cpp' @(
    (Join-Path $repo 'CgltfLoader.cpp'), (Join-Path $repo 'RuntimeEnvironment.cpp'))
$inputs = @(Resolve-TestInputs $InputGlb)
if ([bool]$IndexedArchive -ne [bool]$IndexedArchiveSource -or ($IndexedArchive -and $inputs.Count)) {
    throw 'Use a source-bound IndexedArchive/IndexedArchiveSource pair, or use InputGlb.'
}
if ($ReceiverAuditLog -and !$IndexedArchive) { throw 'ReceiverAuditLog requires the source-bound archive.' }
if ($IndexedArchive) {
    $pair=@(Resolve-TestInputs @($IndexedArchive,$IndexedArchiveSource))
    if ($ReceiverAuditLog) { $pair+=@(Resolve-TestInputs @($ReceiverAuditLog)) }
    & $own --indexed-archive @pair
} else { & $own @inputs }
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($inputs.Count) { Write-Host "Fixture archives: $work" }
if ($UeReferenceArchive.Count) {
    $checkReference = Build-Checker 'ue-reference-readback' 'Verify-IsekaiNanitePageArchive.cpp'
    foreach ($archive in @(Resolve-TestInputs $UeReferenceArchive)) {
        & $checkReference $archive
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}

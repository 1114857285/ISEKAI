$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\IsekaiOrdinaryBuildStorage.ps1')
. (Join-Path $PSScriptRoot '..\IsekaiProjectTemp.ps1')

$root = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$count = 0
function Assert-Case([bool]$ok,[string]$case) {
    if (!$ok) { throw "Ordinary build storage regression: $case" }
    $script:count++
}
function Refuses([scriptblock]$run,[string]$fragment) {
    try {
        $null = & $run
        return $false
    } catch { return $_.Exception.Message.Contains($fragment) }
}

Assert-Case ($null -eq (Assert-IsekaiOrdinaryBuildSpace 512MB)) 'the project can build at the free-space threshold'
Assert-Case (Refuses { Assert-IsekaiOrdinaryBuildSpace (512MB-1) } '512 MiB') 'reports low project space, with no C: fallback'
Assert-Case (Refuses { Get-IsekaiProjectTemp -ProjectRoot 'C:\Windows' -Kind build } 'outside C:') 'cannot create a system-drive temp tree'
$build = Get-IsekaiProjectTemp -ProjectRoot $root -Kind build
$ai = Get-IsekaiProjectTemp -ProjectRoot $root -Kind ai-native
Assert-Case ($build -eq (Join-Path $root '.codex-work\temp\build')) 'compiler scratch stays in the checkout'
Assert-Case ($ai -eq (Join-Path $root '.codex-work\temp\ai-native')) 'AI Native scratch stays in the checkout'
Assert-Case ((Test-Path -LiteralPath $build -PathType Container) -and (Test-Path -LiteralPath $ai -PathType Container)) 'both scratch directories are usable'
Assert-Case ($build -eq (Get-IsekaiProjectTemp -ProjectRoot $root -Kind build)) 'same checkout reuses its scratch root'

Write-Output "Ordinary build storage: $count routing checks passed (no game, no MSBuild)."

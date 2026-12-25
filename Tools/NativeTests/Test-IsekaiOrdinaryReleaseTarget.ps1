[CmdletBinding()]
param([Parameter(Mandatory)][string]$MSBuild)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$project = Join-Path $root 'Codes.vcxproj'
. (Join-Path $root 'Tools\IsekaiOrdinaryBuildStorage.ps1')

function Get-EvaluatedProperties {
    param([string[]]$GlobalProperties)
    $keys = 'TargetPath,IsekaiGreenfallReviewBuild,IsekaiSnowfallValleyReviewBuild,IsekaiWildForestReviewBuild'
    $output = & $MSBuild $project /nologo /p:Configuration=Release /p:Platform=x64 "-getProperty:$keys" @GlobalProperties
    if ($LASTEXITCODE -ne 0) { throw "MSBuild property evaluation failed ($LASTEXITCODE): $output" }
    ($output | Out-String | ConvertFrom-Json).Properties
}

$previewRoot = Join-Path $root '.codex-work\fixture-map-review-output'
$ambient = [ordered]@{
    OutDir = $previewRoot + '\'
    TargetName = 'OtherMap'
    TargetExt = '.exe'
    IsekaiGreenfallReviewBuild = 'true'
    IsekaiSnowfallValleyReviewBuild = 'true'
    IsekaiWildForestReviewBuild = 'true'
}
$saved = @{}
try {
    foreach ($key in $ambient.Keys) {
        $saved[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
        [Environment]::SetEnvironmentVariable($key, $ambient[$key], 'Process')
    }

    $unlocked = Get-EvaluatedProperties
    if ($unlocked.TargetPath -ne (Join-Path $previewRoot 'OtherMap.exe') -or
        $unlocked.IsekaiGreenfallReviewBuild -ne 'true') {
        throw 'The negative fixture did not reproduce the unpinned MSBuild target.'
    }

    $pinned = Get-EvaluatedProperties -GlobalProperties @(Get-IsekaiOrdinaryReleaseTargetArguments -ProjectRoot $root)
    if ($pinned.TargetPath -ne (Join-Path $root 'x64\Release\ISEKAI.exe')) {
        throw "Ordinary Release resolved to the wrong executable: $($pinned.TargetPath)"
    }
    foreach ($review in @('IsekaiGreenfallReviewBuild', 'IsekaiSnowfallValleyReviewBuild', 'IsekaiWildForestReviewBuild')) {
        if ($pinned.$review -ne 'false') { throw "Ordinary Release inherited the review flag $review." }
    }
    "Unpinned output reproduced; ordinary Release pins $($pinned.TargetPath) and disables all three map review variants. No build or game started."
} finally {
    foreach ($key in $saved.Keys) {
        $value = if ($null -eq $saved[$key]) { [NullString]::Value } else { $saved[$key] }
        [Environment]::SetEnvironmentVariable($key, $value, 'Process')
    }
}

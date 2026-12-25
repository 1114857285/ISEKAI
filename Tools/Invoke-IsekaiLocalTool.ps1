[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Program,
    [string[]]$Arguments = @()
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$projectRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'IsekaiProjectTemp.ps1')
$projectTemp = Get-IsekaiProjectTemp -ProjectRoot $projectRoot -Kind test
$application = Get-Command -Name $Program -CommandType Application -ErrorAction Stop
$childPaths = [ordered]@{
    TEMP = $projectTemp
    TMP = $projectTemp
    TMPDIR = $projectTemp
    PIP_CACHE_DIR = Join-Path $projectTemp 'pip-cache'
    NPM_CONFIG_CACHE = Join-Path $projectTemp 'npm-cache'
    UV_CACHE_DIR = Join-Path $projectTemp 'uv-cache'
    PYTHONPYCACHEPREFIX = Join-Path $projectTemp 'python-cache'
}
$originalPaths = @{}
foreach ($entry in $childPaths.GetEnumerator()) {
    $item = Get-Item -LiteralPath $entry.Value -Force -ErrorAction SilentlyContinue
    if ($item -and (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint))) {
        throw "Tool cache path must be a project directory: $($entry.Value)"
    }
    $originalPaths[$entry.Key] = [Environment]::GetEnvironmentVariable($entry.Key, 'Process')
}
Push-Location -LiteralPath $projectRoot
try {
    foreach ($entry in $childPaths.GetEnumerator()) {
        [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
    }
    & $application[0].Source @Arguments
    $toolExitCode = $LASTEXITCODE
}
finally {
    foreach ($name in $originalPaths.Keys) {
        # Windows PowerShell and PowerShell 7 use NullString to remove an
        # inherited name without leaving behind the wrapper's setting.
        $value = $originalPaths[$name]
        if ($null -eq $value) { $value = [NullString]::Value }
        [Environment]::SetEnvironmentVariable($name, $value, 'Process')
    }
    Pop-Location
}
exit $toolExitCode

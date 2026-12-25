# Run from MSBuild once per x64 Release output, including isolated builds.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
. (Join-Path $PSScriptRoot 'IsekaiProjectTemp.ps1')
. (Join-Path $PSScriptRoot 'PhysicsToolchain.ps1')
$out = Get-Item -LiteralPath $OutputDirectory -Force
if (!$out.PSIsContainer -or !$out.Parent -or [IO.Path]::GetPathRoot($out.FullName) -ine [IO.Path]::GetPathRoot($root)) {
    throw 'Crown shader output must be a directory on the project drive.'
}
for ($parent=$out; $parent; $parent=$parent.Parent) {
    if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Redirected build output: $parent" }
}
$build = Get-IsekaiProjectTemp -ProjectRoot $root -Kind build
$exe = Join-Path $build 'BakeCrownWater.exe'
$obj = Join-Path $build 'BakeCrownWater.obj'
foreach ($path in @($exe,$obj)) {
    if ((Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Redirected compiler output: $path"
    }
}
$prior = @($env:TEMP,$env:TMP,$env:TMPDIR)
Push-Location $root
try {
    $env:TEMP = $env:TMP = $env:TMPDIR = $build
    $source = 'Tools\BakeCrownWater.cpp'
    $inputs = Get-Item -LiteralPath @($source,$PSCommandPath,'CrownWaterPrograms.h','CrownShader.h','LegionDeviceShaders.h')
    if (!(Test-Path -LiteralPath $exe -PathType Leaf) -or
        $inputs.Where({$_.LastWriteTimeUtc -gt (Get-Item -LiteralPath $exe).LastWriteTimeUtc}).Count) {
        # Prefer the compiler and SDK selected by the active VC build.
        $cl = Get-Command -Name cl.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        $tc = if ($cl -and $env:INCLUDE -and $env:LIB) {
            [pscustomobject]@{Cl=$cl.Source;Includes=@();Libraries=@()}
        } else { Get-PhysicsToolchain }
        & $tc.Cl /nologo /EHsc /O2 /std:c++17 /utf-8 /W4 /WX /DNOMINMAX @($tc.Includes) $source "/Fe:$exe" "/Fo:$obj" /link @($tc.Libraries)
        if ($LASTEXITCODE) { throw "Shader compiler helper failed ($LASTEXITCODE)" }
    }
    & $exe $out.FullName
    if ($LASTEXITCODE) { throw "Water shader build failed ($LASTEXITCODE)" }
} finally {
    $env:TEMP,$env:TMP,$env:TMPDIR = $prior
    Pop-Location
}

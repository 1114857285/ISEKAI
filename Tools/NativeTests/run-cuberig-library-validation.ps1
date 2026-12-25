[CmdletBinding()]
param(
    [string] $Blender,
    [string] $VisualStudio = 'D:\Program Files\Microsoft Visual Studio\2026',
    [string] $Python = 'python'
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Push-Location $repo
try {
    if (!$Blender) {
        $installed = Get-Command blender.exe -ErrorAction SilentlyContinue
        $Blender = if ($installed) { $installed.Source } else { 'D:\Blender Foundation\blender.exe' }
    }
    $Blender = (Resolve-Path -LiteralPath $Blender).Path
    $addon = Get-ChildItem -Path ((Split-Path -Parent $Blender) + '\*\scripts\addons_core\io_scene_fbx\parse_fbx.py') |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (!$addon) { throw "Cannot find Blender's standalone FBX reader" }
    $run = Join-Path $repo ('.codex-work\cuberig-library-' + [Guid]::NewGuid().ToString('N'))
    $null = New-Item -Type Directory -Path $run
    $oracle = Join-Path $run oracle
    Write-Host "Offline original FBX pose export, all clips. Evidence: $run"
    & $Blender -b -t 1 --python-exit-code 1 --python Tools/NativeTests/export-cuberig-source-oracle.py -- --output $oracle > (Join-Path $run export.log)
    if ($LASTEXITCODE) { throw "FBX source-pose export failed; see $run\export.log" }
    & $Python Tools/NativeTests/inspect-cuberig-library.py --fbx-addon $addon.DirectoryName --oracle $oracle --report (Join-Path $run source.json)
    if ($LASTEXITCODE) { throw 'FBX inventory and product identity verification failed' }
    $dev = Join-Path (Resolve-Path -LiteralPath $VisualStudio).Path 'Common7\Tools\VsDevCmd.bat'
    $obj = Join-Path $run parity.obj
    $exe = Join-Path $run parity.exe
    & cmd.exe /d /c ('call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++17 /utf-8 /EHsc /O2 /MD /DNOMINMAX /W4 /Fo"{1}" /Fe"{2}" Tests\CubeRigLibrarySourceParityTests.cpp' -f $dev,$obj,$exe)
    if ($LASTEXITCODE) { throw 'Native product-reader parity test failed to build' }
    & $exe Res/Gameplay/CubeRig/Library/animation_manifest.cuberigmanifest $oracle > (Join-Path $run native.log)
    if ($LASTEXITCODE) { throw "Native parity failed; see $run\native.log" }
    Get-Content -Tail 1 (Join-Path $run native.log)
} finally {
    Pop-Location
}

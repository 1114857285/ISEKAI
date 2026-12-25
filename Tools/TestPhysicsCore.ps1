# AI_NAV_PHYSICS_CORE_TESTS
# Builds and runs Tests/PhysicsCoreTests.cpp. Output stays on the project drive.
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'PhysicsToolchain.ps1')
$tc = Get-PhysicsToolchain
$out = Join-Path $root '.codex-work\temp\test\physics'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe = Join-Path $out 'PhysicsCoreTests.exe'
& $tc.Cl /nologo /EHsc /O2 /std:c++17 /utf-8 /W4 /WX /DNOMINMAX @($tc.Includes) (Join-Path $root 'Tests\PhysicsCoreTests.cpp') "/Fe:$exe" "/Fo:$out\" /link @($tc.Libraries)
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $exe
exit $LASTEXITCODE

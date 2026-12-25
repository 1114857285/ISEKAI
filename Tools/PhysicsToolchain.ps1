# AI_NAV_PHYSICS_CORE_TESTS
# Shared MSVC / Windows SDK discovery for the physics test tools.
function Get-PhysicsToolchain {
    $compilerRoot = 'D:\Program Files\Microsoft Visual Studio\2026\VC\Tools\MSVC'
    $compiler = Get-ChildItem -LiteralPath $compilerRoot -Directory |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
    $sdkRoot = 'C:\Program Files (x86)\Windows Kits\10'
    $sdk = Get-ChildItem -LiteralPath (Join-Path $sdkRoot 'Include') -Directory |
        Where-Object { $_.Name -match '^\d+\.\d+\.\d+\.\d+$' } |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
    if (!$compiler -or !$sdk) { throw 'MSVC / Windows SDK not found' }
    $inc = Join-Path $sdkRoot "Include\$($sdk.Name)"
    $lib = Join-Path $sdkRoot "Lib\$($sdk.Name)"
    [pscustomobject]@{
        Cl = Join-Path $compiler.FullName 'bin\Hostx64\x64\cl.exe'
        Includes = @(
            ('/I' + (Join-Path $compiler.FullName 'include')),
            ('/I' + (Join-Path $inc 'ucrt')), ('/I' + (Join-Path $inc 'um')),
            ('/I' + (Join-Path $inc 'shared')), ('/I' + (Join-Path $inc 'winrt')))
        Libraries = @(
            ('/LIBPATH:' + (Join-Path $compiler.FullName 'lib\x64')),
            ('/LIBPATH:' + (Join-Path $lib 'ucrt\x64')), ('/LIBPATH:' + (Join-Path $lib 'um\x64')))
    }
}

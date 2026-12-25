param(
	[ValidateSet("Debug", "Release")]
	[string]$Configuration = "Debug",
	[ValidateSet("MsBuild", "CMake")]
	[string]$Mode = "MsBuild",
	[string]$MSBuildPath = "",
	[switch]$Clean
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$libDir = Join-Path $root ("lib\" + $Configuration)
$libPath = Join-Path $libDir "Jolt.lib"
$readyPath = Join-Path $libDir "Jolt.lib.ready"

function Find-MSBuild {
	if ($MSBuildPath -and (Test-Path -LiteralPath $MSBuildPath)) {
		return $MSBuildPath
	}
	if ($env:MSBUILD_EXE_PATH -and (Test-Path -LiteralPath $env:MSBUILD_EXE_PATH)) {
		return $env:MSBUILD_EXE_PATH
	}

	$explicit = "D:\Program Files\Microsoft Visual Studio\2026\MSBuild\Current\Bin\MSBuild.exe"
	if (Test-Path -LiteralPath $explicit) {
		return $explicit
	}

	$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
	if (Test-Path -LiteralPath $vswhere) {
		$found = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe | Select-Object -First 1
		if ($found -and (Test-Path -LiteralPath $found)) {
			return $found
		}
	}

	throw "MSBuild.exe was not found. Open a Developer PowerShell, or update Find-MSBuild in BuildJoltVendor.ps1."
}

function Clear-ReadyMarker {
	if (Test-Path -LiteralPath $readyPath) {
		Remove-Item -LiteralPath $readyPath -Force
	}
}

Clear-ReadyMarker
New-Item -ItemType Directory -Force -Path $libDir | Out-Null

if ($Clean) {
	$buildDir = if ($Mode -eq "MsBuild") { Join-Path $root "build\msbuild\$Configuration" } else { Join-Path $root "build\cmake-$Configuration" }
	if (Test-Path -LiteralPath $buildDir) {
		Remove-Item -LiteralPath $buildDir -Recurse -Force
	}
	if (Test-Path -LiteralPath $libPath) {
		Remove-Item -LiteralPath $libPath -Force
	}
}

if ($Mode -eq "MsBuild") {
	$project = Join-Path $root "JoltVendor.vcxproj"
	$msbuild = Find-MSBuild
	& $msbuild $project /t:Rebuild /p:Configuration=$Configuration /p:Platform=x64 /m
	if ($LASTEXITCODE -ne 0) {
		throw "MSBuild failed while rebuilding JoltVendor.vcxproj ($Configuration)."
	}
}
else {
	$buildDir = Join-Path $root ("build\cmake-" + $Configuration)
	if ($Clean -and (Test-Path -LiteralPath $buildDir)) {
		Remove-Item -LiteralPath $buildDir -Recurse -Force
	}
	cmake -S $root -B $buildDir -G "Visual Studio 18 2026" -A x64 -T v143 `
		-DUSE_STATIC_MSVC_RUNTIME_LIBRARY=OFF `
		-DENABLE_OBJECT_STREAM=OFF `
		-DJPH_USE_CPU_COMPUTE=OFF `
		-DJPH_USE_DX12=OFF `
		-DJPH_USE_VK=OFF `
		-DJPH_USE_MTL=OFF `
		-DDEBUG_RENDERER_IN_DEBUG_AND_RELEASE=OFF `
		-DPROFILER_IN_DEBUG_AND_RELEASE=OFF `
		-DUSE_AVX2=OFF `
		-DUSE_AVX=OFF `
		-DUSE_SSE4_1=OFF `
		-DUSE_SSE4_2=OFF `
		-DUSE_LZCNT=OFF `
		-DUSE_TZCNT=OFF `
		-DUSE_F16C=OFF `
		-DUSE_FMADD=OFF
	if ($LASTEXITCODE -ne 0) {
		throw "CMake configure failed for Jolt vendor."
	}

	cmake --build $buildDir --config $Configuration --target Jolt --parallel
	if ($LASTEXITCODE -ne 0) {
		throw "CMake build failed for Jolt vendor."
	}

	$builtLib = Get-ChildItem -LiteralPath $buildDir -Recurse -Filter Jolt.lib -ErrorAction SilentlyContinue |
		Where-Object { $_.FullName -like ("*" + [IO.Path]::DirectorySeparatorChar + $Configuration + [IO.Path]::DirectorySeparatorChar + "*") } |
		Sort-Object LastWriteTime -Descending |
		Select-Object -First 1
	if (-not $builtLib) {
		throw "Jolt.lib was not produced under $buildDir for configuration $Configuration"
	}
	Copy-Item -LiteralPath $builtLib.FullName -Destination $libPath -Force
}

if (-not (Test-Path -LiteralPath $libPath)) {
	throw "Jolt.lib was not produced at $libPath"
}

$stamp = @(
	"Configuration=$Configuration"
	"Mode=$Mode"
	"GeneratedAt=$(Get-Date -Format o)"
	"Lib=$libPath"
)
Set-Content -LiteralPath $readyPath -Value $stamp -Encoding ASCII
Write-Host ("Jolt vendor lib ready: " + $libPath)
Write-Host ("Ready marker written: " + $readyPath)

param([ValidateSet('Bootstrap','Install','Activate','Ci','DescribeAuthoring','CompileAssembly','InitMapTasks','CheckMapTasks','MapTasks','Workspace','AgentChat','CheckAgentRuntime','CheckNativeData')][string]$Mode='Ci',[string]$RequestPath='',[string]$OutputDirectory='',[string]$CatalogPath='',[string]$ReportPath='',[string]$ConfigPath='',[string]$AgentProfile='')
$ErrorActionPreference='Stop'
$root=[System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$lock=Get-Content -LiteralPath (Join-Path $root 'ThirdParty\AiNativeSdk\ainative-sdk.lock.json') -Raw -Encoding UTF8 | ConvertFrom-Json
if([string]$lock.schema -ne 'ai.native.sdk.consumer_lock.v1' -or $lock.version -isnot [string] -or $lock.version -notmatch '^\d+\.\d+\.\d+$'){throw 'ai_native_sdk_lock_invalid'}
$expectedPackagePath="ThirdParty/AiNativeSdk/packages/$($lock.version)"
if(([string]$lock.packagePath).Replace('\','/') -cne $expectedPackagePath){throw 'ai_native_sdk_lock_package_path_invalid'}
$package=Join-Path $root ("ThirdParty\AiNativeSdk\packages\{0}" -f [string]$lock.version)
$entry=Join-Path $package 'tools\Invoke-AiNativeConsumer.ps1'
$arguments=@('-Mode',$Mode,'-ProjectRoot',$root,'-PackageRoot',$package,'-ProjectId',[string]$lock.projectId)
if($RequestPath){$arguments+=@('-RequestPath',$RequestPath)}
if($OutputDirectory){$arguments+=@('-OutputDirectory',$OutputDirectory)}
if($CatalogPath){$arguments+=@('-CatalogPath',$CatalogPath)}
if($ReportPath){$arguments+=@('-ReportPath',$ReportPath)}
if($ConfigPath){$arguments+=@('-ConfigPath',$ConfigPath)}
if($AgentProfile){$arguments+=@('-AgentProfile',$AgentProfile)}
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $entry @arguments
exit $LASTEXITCODE

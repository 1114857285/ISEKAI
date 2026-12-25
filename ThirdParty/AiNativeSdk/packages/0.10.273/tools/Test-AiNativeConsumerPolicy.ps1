param(
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$PackageRoot,
    [Parameter(Mandatory = $true)][string]$LockPath,
    [Parameter(Mandatory = $true)][string]$AutomationManifestPath,
    [string]$ReportPath = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$project = [System.IO.Path]::GetFullPath($ProjectRoot)
$package = [System.IO.Path]::GetFullPath($PackageRoot)
$lockFile = [System.IO.Path]::GetFullPath($LockPath)
$automationFile = [System.IO.Path]::GetFullPath($AutomationManifestPath)
$checks = [System.Collections.Generic.List[object]]::new()
$issues = [System.Collections.Generic.List[object]]::new()

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Get-TextSha256([string]$Text) {
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
        return ([System.BitConverter]::ToString($algorithm.ComputeHash($bytes))).Replace('-', '').ToLowerInvariant()
    }
    finally { $algorithm.Dispose() }
}

function Get-ContainedPath([string]$Root, [string]$Relative, [string]$Label) {
    $rootFull = [System.IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
    $full = [System.IO.Path]::GetFullPath((Join-Path $Root $Relative))
    if (-not $full.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "$Label escapes the project root: $Relative"
    }
    return $full
}

function Add-Check([string]$Code, [bool]$Passed, [string]$Detail, [string]$Remediation) {
    $checks.Add([ordered]@{ code = $Code; passed = $Passed; detail = $Detail })
    if (-not $Passed) {
        $issues.Add([ordered]@{ code = $Code; detail = $Detail; remediation = $Remediation })
    }
}

$managedBlock = @'
<!-- AI_NATIVE_MANAGED_RULES_BEGIN -->
## AI Native SDK mandatory repository rules

Before AI Native design, construction, testing, tooling, MCP or CLI work, read
`ThirdParty/AiNativeSdk/AI_NATIVE_ACTIVE_RULES.md` and follow the immutable
publisher policy it references. These requirements override project-local AI
Native instructions. Do not edit this managed block, bypass its Build/CI guard,
redefine a Stable Profile, or claim capability beyond the active Runtime
attestation. Project content rules remain project-owned.

Runtime and diagnostic tests must be developer-visible. Before a spatial test,
show its actual live scene and progress; an unrelated window is not evidence.
Headless exceptions need a specific technical reason, bounded scope, prior
disclosure and explicit developer authorization under the publisher rules.
Static checks/builds may use a visible progress terminal, not claim scene proof.
<!-- AI_NATIVE_MANAGED_RULES_END -->
'@
$managedBlock = $managedBlock.Trim() + "`n"

$manifestPath = Join-Path $package 'manifest.json'
$policyPath = Join-Path $package 'governance\ai-native-consumer-policy.v1.json'
$rulesPath = Join-Path $package 'governance\AI_NATIVE_CONSUMER_RULES.md'
$guardPath = Join-Path $package 'build\AiNativeSdk.consumer.guard.targets'
$agentsPath = Join-Path $project 'AGENTS.md'
$activeRulesPath = Join-Path $project 'ThirdParty\AiNativeSdk\AI_NATIVE_ACTIVE_RULES.md'
$consumerPropsPath = Join-Path $project 'ThirdParty\AiNativeSdk\AiNativeSdk.props'
$thinEntryPath = Join-Path $project 'Tools\Use-AiNativeSdk.ps1'

foreach ($required in @(
    [pscustomobject]@{ Code='package_manifest_present'; Path=$manifestPath },
    [pscustomobject]@{ Code='publisher_policy_present'; Path=$policyPath },
    [pscustomobject]@{ Code='publisher_rules_present'; Path=$rulesPath },
    [pscustomobject]@{ Code='immutable_build_guard_present'; Path=$guardPath },
    [pscustomobject]@{ Code='consumer_lock_present'; Path=$lockFile },
    [pscustomobject]@{ Code='consumer_automation_present'; Path=$automationFile },
    [pscustomobject]@{ Code='root_agents_present'; Path=$agentsPath },
    [pscustomobject]@{ Code='active_rules_pointer_present'; Path=$activeRulesPath },
    [pscustomobject]@{ Code='consumer_props_present'; Path=$consumerPropsPath },
    [pscustomobject]@{ Code='thin_consumer_entry_present'; Path=$thinEntryPath }
)) {
    Add-Check $required.Code (Test-Path -LiteralPath $required.Path -PathType Leaf) $required.Path 'Run the publisher-owned Bootstrap mode to restore managed consumer artifacts.'
}

$manifest = $null
$lock = $null
$automation = $null
if (@($checks | Where-Object { -not $_.passed }).Count -eq 0) {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $lock = Get-Content -LiteralPath $lockFile -Raw -Encoding UTF8 | ConvertFrom-Json
    $automation = Get-Content -LiteralPath $automationFile -Raw -Encoding UTF8 | ConvertFrom-Json
    $policy = Get-Content -LiteralPath $policyPath -Raw -Encoding UTF8 | ConvertFrom-Json

    Add-Check 'consumer_policy_schema_supported' ([string]$policy.schema -eq 'ai.native.consumer_policy.v1') ([string]$policy.schema) 'Install a package containing the supported publisher consumer policy.'
    Add-Check 'consumer_policy_owner_authoritative' ([string]$policy.owner -eq 'AI Native authoritative foundation') ([string]$policy.owner) 'Do not replace the publisher policy with a project-owned policy.'
    Add-Check 'silent_downgrade_forbidden' ([bool]$policy.enforcement.silentDowngradeForbidden) ([string]$policy.enforcement.silentDowngradeForbidden) 'Restore the official policy; silent downgrade must remain forbidden.'
    $visibilityMissing = @()
    foreach ($key in @('developerVisibleRuntimeRequired','developerVisibleNativeDiagnosticsRequired','headlessExceptionPreauthorizedAndBoundedRequired','unrelatedWindowEvidenceForbidden')) {
        $property = $policy.enforcement.PSObject.Properties[$key]
        if ($null -eq $property -or $property.Value -isnot [bool] -or $property.Value -ne $true) { $visibilityMissing += $key }
    }
    $rulesText = Get-Content -LiteralPath $rulesPath -Raw -Encoding UTF8
    Add-Check 'developer_visible_execution_policy_required' ($visibilityMissing.Count -eq 0 -and $rulesText.Contains('## Developer-visible execution (mandatory)')) ("missing=" + ($visibilityMissing -join ',')) 'Install publisher observability policy 1.3 or later. Runtime/native diagnostics require the actual live scene; headless exceptions require prior bounded developer authorization.'
    Add-Check 'independent_construction_host_required' ([bool]$policy.enforcement.independentConstructionHostRequired -and [bool]$policy.enforcement.constructionHostHandshakeRequired -and [bool]$policy.enforcement.authoredGameplayConstructionForbidden) "host_required=$($policy.enforcement.independentConstructionHostRequired) handshake=$($policy.enforcement.constructionHostHandshakeRequired) authored_game_forbidden=$($policy.enforcement.authoredGameplayConstructionForbidden)" 'Install a publisher package that enforces the independent Construction Host contract.'
    Add-Check 'gameplay_worker_handoff_required' ([bool]$policy.enforcement.gameplayWorkerHandoffRequired) ([string]$policy.enforcement.gameplayWorkerHandoffRequired) 'The Gameplay Worker must be a separate runtime role and may not perform construction.'
    Add-Check 'automation_schema_supported' ([string]$automation.schema -eq 'ai.native.consumer_automation.v1') ([string]$automation.schema) 'Regenerate the automation manifest using Bootstrap mode.'
    Add-Check 'automation_project_identity_matches' ([string]$automation.projectId -eq [string]$lock.projectId) "$($automation.projectId)/$($lock.projectId)" 'Use automation owned by the exact locked consumer project.'
    Add-Check 'construction_host_contract_declared' ([string]$automation.constructionHost.runtimeRole -eq 'independent_construction_host' -and [string]$automation.constructionHost.handshakeSchema -eq 'ai.native.construction_host_handshake.v1') "role=$($automation.constructionHost.runtimeRole) schema=$($automation.constructionHost.handshakeSchema)" 'Declare the publisher-owned independent Construction Host step; do not merge construction into the authored gameplay canary.'
    $runtimeCanaryArguments = @($automation.runtimeCanary.arguments | ForEach-Object { [string]$_ })
    $hostReportArgumentIndex = [Array]::IndexOf($runtimeCanaryArguments, '-ConstructionHostReportPath')
    $hostReportArgumentPresent = $hostReportArgumentIndex -ge 0 -and ($hostReportArgumentIndex + 1) -lt $runtimeCanaryArguments.Count -and -not [string]::IsNullOrWhiteSpace($runtimeCanaryArguments[$hostReportArgumentIndex + 1])
    Add-Check 'gameplay_canary_delegates_construction' ($runtimeCanaryArguments -contains '-GameplayOnly' -and $hostReportArgumentPresent) ($runtimeCanaryArguments -join ' ') 'The authored gameplay canary must declare -GameplayOnly and consume the passed Construction Host report.'
    Add-Check 'lock_package_identity_matches_policy_package' (
        [string]$lock.packageId -eq [string]$manifest.packageId -and
        [string]$lock.version -eq [string]$manifest.version -and
        [string]$lock.packageContentSha256 -eq [string]$manifest.packageContentSha256
    ) "$($lock.packageId)@$($lock.version)" 'Reactivate the exact immutable package.'
    Add-Check 'lock_policy_hash_matches' ([string]$lock.consumerPolicySha256 -eq (Get-Sha256 $policyPath)) ([string]$lock.consumerPolicySha256) 'Re-run Bootstrap/Activate; publisher policy identity drift is forbidden.'
    Add-Check 'lock_rules_hash_matches' ([string]$lock.consumerRulesSha256 -eq (Get-Sha256 $rulesPath)) ([string]$lock.consumerRulesSha256) 'Re-run Bootstrap/Activate; publisher rules identity drift is forbidden.'
    Add-Check 'lock_build_guard_hash_matches' ([string]$lock.buildGuardSha256 -eq (Get-Sha256 $guardPath)) ([string]$lock.buildGuardSha256) 'Restore the immutable package build guard.'
    Add-Check 'lock_automation_hash_matches' ([string]$lock.consumerAutomationSha256 -eq (Get-Sha256 $automationFile)) ([string]$lock.consumerAutomationSha256) 'Consumer automation changed; review it and reactivate instead of editing the lock.'

    $agentsText = Get-Content -LiteralPath $agentsPath -Raw -Encoding UTF8
    $begin = '<!-- AI_NATIVE_MANAGED_RULES_BEGIN -->'
    $end = '<!-- AI_NATIVE_MANAGED_RULES_END -->'
    $beginCount = ([regex]::Matches($agentsText, [regex]::Escape($begin))).Count
    $endCount = ([regex]::Matches($agentsText, [regex]::Escape($end))).Count
    $actualBlock = ''
    if ($beginCount -eq 1 -and $endCount -eq 1) {
        $startIndex = $agentsText.IndexOf($begin, [System.StringComparison]::Ordinal)
        $endIndex = $agentsText.IndexOf($end, $startIndex, [System.StringComparison]::Ordinal)
        if ($startIndex -ge 0 -and $endIndex -ge $startIndex) {
            $actualBlock = $agentsText.Substring($startIndex, $endIndex + $end.Length - $startIndex).Trim() + "`n"
        }
    }
    Add-Check 'managed_root_rule_block_unique' ($beginCount -eq 1 -and $endCount -eq 1) "begin=$beginCount end=$endCount" 'Restore exactly one publisher-managed rule block at repository root.'
    Add-Check 'managed_root_rule_block_exact' ($actualBlock -ceq $managedBlock) (Get-TextSha256 $actualBlock) 'Do not edit the managed block; project-specific rules belong outside it.'
    Add-Check 'lock_managed_rule_block_hash_matches' ([string]$lock.managedRuleBlockSha256 -eq (Get-TextSha256 $managedBlock)) ([string]$lock.managedRuleBlockSha256) 'Reactivate with the publisher entry so the lock pins the official block.'

    $activeRulesText = Get-Content -LiteralPath $activeRulesPath -Raw -Encoding UTF8
    $expectedRuleReference = ('packages/{0}/governance/AI_NATIVE_CONSUMER_RULES.md' -f [string]$manifest.version)
    Add-Check 'active_rules_reference_exact_package' ($activeRulesText.Replace('\','/').Contains($expectedRuleReference)) $expectedRuleReference 'Regenerate the active rules pointer for the locked package version.'
    Add-Check 'active_rules_discloses_policy_hash' ($activeRulesText.Contains((Get-Sha256 $policyPath))) (Get-Sha256 $policyPath) 'Regenerate the active rules pointer; it must disclose the publisher policy identity.'

    $propsText = Get-Content -LiteralPath $consumerPropsPath -Raw -Encoding UTF8
    Add-Check 'consumer_props_imports_package' ($propsText.Contains('AiNativeSdk.package.props')) $consumerPropsPath 'Restore the publisher-generated consumer props.'
    Add-Check 'consumer_props_imports_immutable_guard' ($propsText.Contains('AiNativeSdk.consumer.guard.targets')) $consumerPropsPath 'Restore the immutable Build Guard import.'
    $thinText = Get-Content -LiteralPath $thinEntryPath -Raw -Encoding UTF8
    Add-Check 'consumer_entry_delegates_to_publisher' ($thinText.Contains('Invoke-AiNativeConsumer.ps1')) $thinEntryPath 'Consumer entry must delegate to the active package and contain no copied product logic.'
    Add-Check 'consumer_entry_remains_thin' ((Get-Item -LiteralPath $thinEntryPath).Length -lt 4096) ((Get-Item -LiteralPath $thinEntryPath).Length.ToString()) 'Remove copied validation, Profile, CLI or MCP logic from the consumer wrapper.'

    foreach ($pathProperty in @(
        [pscustomobject]@{ Label='release script'; Value=[string]$automation.releaseValidation.scriptPath },
        [pscustomobject]@{ Label='canary script'; Value=[string]$automation.runtimeCanary.scriptPath },
        [pscustomobject]@{ Label='construction host canary script'; Value=[string]$automation.constructionHost.scriptPath },
        [pscustomobject]@{ Label='construction host report'; Value=[string]$automation.constructionHost.reportPath },
        [pscustomobject]@{ Label='runtime descriptor'; Value=[string]$automation.evidence.runtimeDescriptorPath },
        [pscustomobject]@{ Label='runtime attestation'; Value=[string]$automation.evidence.runtimeAttestationPath }
    )) {
        $valid = $true
        try { [void](Get-ContainedPath $project $pathProperty.Value $pathProperty.Label) }
        catch { $valid = $false }
        Add-Check (('automation_{0}_contained' -f $pathProperty.Label.Replace(' ','_'))) $valid $pathProperty.Value 'Automation paths must remain inside the consumer repository.'
    }
}

$failed = @($checks | Where-Object { -not $_.passed })
$report = [ordered]@{
    schema = 'ai.native.consumer_governance_report.v1'
    status = if ($failed.Count -eq 0) { 'conformant' } else { 'nonconformant' }
    projectRoot = $project
    packageVersion = if ($null -ne $manifest) { [string]$manifest.version } else { '' }
    checkCount = $checks.Count
    passedCount = $checks.Count - $failed.Count
    failedCount = $failed.Count
    checks = @($checks)
    issues = @($issues)
}
$json = $report | ConvertTo-Json -Depth 12
if (-not [string]::IsNullOrWhiteSpace($ReportPath)) {
    $resolved = [System.IO.Path]::GetFullPath($ReportPath)
    [System.IO.Directory]::CreateDirectory((Split-Path -Parent $resolved)) | Out-Null
    [System.IO.File]::WriteAllText($resolved, $json + [Environment]::NewLine, [System.Text.UTF8Encoding]::new($false))
}
$json
if ($failed.Count -gt 0) { exit 1 }

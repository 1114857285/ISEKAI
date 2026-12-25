[CmdletBinding()]
param(
    [string]$ProjectRoot = '',
    [string]$ExecutablePath = '',
    [string]$OutputDirectory = '',
    [switch]$PropertyOnly,
    [ValidateRange(5,60)][int]$StartupTimeoutSeconds = 30,
    [ValidateRange(2,30)][int]$CommandTimeoutSeconds = 15
)
# Bounded native binding fixture, not a map/Actor/lighting quality acceptance.
# Run only after announcing the visible independent Host to the developer.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (-not $ProjectRoot) { $ProjectRoot = Join-Path $PSScriptRoot '../..' }
$ProjectRoot = [IO.Path]::GetFullPath($ProjectRoot).TrimEnd('\','/')
$lock = Get-Content -LiteralPath (Join-Path $ProjectRoot 'ThirdParty/AiNativeSdk/ainative-sdk.lock.json') -Raw -Encoding UTF8 | ConvertFrom-Json
if ($lock.version -cne '0.10.204') { throw 'native_data_retest_requires_installed_sdk204' }
$packageRoot = Join-Path $ProjectRoot 'ThirdParty/AiNativeSdk/packages/0.10.204'
$publisherTools = Join-Path $packageRoot 'tools'
$startBinding = Join-Path $ProjectRoot 'Tools/AiNativeSdk/Start-IsekaiAiNativeConstructionShowcase.ps1'
$adapterBinding = Join-Path $ProjectRoot 'Tools/AiNativeSdk/Invoke-IsekaiAiNativeAdapter.ps1'
$captureBinding = Join-Path $publisherTools 'Capture-AiNativeVisibleClient.ps1'
Import-Module (Join-Path $publisherTools 'AiNativeConstructionLifecycle.psm1') -Force
Import-Module (Join-Path $publisherTools 'AiNativeForegroundReadiness.psm1') -Force
if (-not $ExecutablePath) { $ExecutablePath = Join-Path $ProjectRoot 'x64/Release/ISEKAI.exe' }
$ExecutablePath = [IO.Path]::GetFullPath($ExecutablePath)
if (-not (Test-Path -LiteralPath $ExecutablePath -PathType Leaf)) { throw 'native_data_release_executable_missing' }
$stamp = Get-Date -Format 'yyyyMMdd_HHmmssfff'
$runId = 'native-data-' + $stamp + '-' + [guid]::NewGuid().ToString('N').Substring(0,8)
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $ProjectRoot ('.codex-work/data-provenance-binding203/visible/' + $runId) }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$allowedOutput = [IO.Path]::GetFullPath((Join-Path $ProjectRoot '.codex-work')).TrimEnd('\','/') + '\'
if (-not $OutputDirectory.StartsWith($allowedOutput,[StringComparison]::OrdinalIgnoreCase)) { throw 'native_data_output_outside_work_directory' }
if (Test-Path -LiteralPath $OutputDirectory) { throw 'native_data_fresh_output_required' }
[IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
$controlDirectory = Join-Path $OutputDirectory 'control'
[IO.Directory]::CreateDirectory($controlDirectory) | Out-Null
$sessionPath = Join-Path $controlDirectory 'session.json'
$ownerProcess = Get-Process -Id $PID
$ownerTicks = $ownerProcess.StartTime.ToUniversalTime().Ticks.ToString()
$pwsh = Join-Path $PSHOME 'pwsh.exe'
if (-not (Test-Path -LiteralPath $pwsh)) { $pwsh = 'powershell.exe' }
$utf8 = [Text.UTF8Encoding]::new($false)
$script:session = $null
$script:lastFrame = -1L
$script:guardIndex = 0
$script:dataCursor = 0L
$script:dataEpoch = 0L
$script:visibleReceipts = [Collections.Generic.List[object]]::new()
$script:commands = [Collections.Generic.List[object]]::new()
$report = [ordered]@{
    schema='ai.native.consumer_data_binding_visible_retest.v2';runId=$runId;status='failed';error='';cleanupError='';cleanupEvidenceError=''
    packageVersion='0.10.204';dataComponentVersion='2.0.0';editorPropertyComponentVersion='1.0.0';packageManifestSha256=(Get-FileHash (Join-Path $packageRoot 'manifest.json')).Hash
    executable=$ExecutablePath;executableSha256=(Get-FileHash $ExecutablePath).Hash
    fixtureKind='compound_model';mapTopologyVerified=$false;actorPlaytestAuthorized=$false
    visiblePointLightVerified=$false;visibleUndoRedoVerified=$false;visibleTransformWriteVerified=$false
    visiblePointLightCreationVerified=$false;visiblePointLightIntensityMutationVerified=$false;textEvidenceRoundtripVerified=$false
    pointLightIntensityMutationStatus='not_reached';pointLightCreation=$null;pointLightEdit=$null;textEvidenceRoundtrip=$null
    publisherParityVerified=$false;allEngineDataCovered=$false
    plannedCoverage=@('bounded entity/transform/request lifecycle binding','complete native text-evidence readback','owned session Undo/Redo identity','PointLight creation field/readback/submission','same-camera full-client evidence')
    claims=@()
    limitations=@('PointLight creation is not same-entity intensity mutation; complete light canary and publisher parity remain false',
        'PointLight submission plus screenshots is not pixel-level illumination causality, shadow/GI or lighting quality acceptance',
        'fixtureVolume/material/GPU remain uncovered','legacy transform, if reached, occurs after owned Undo/Redo and appearance; no subsequent owned Undo claim')
    cleanup=$null;cleanupEvidence=@();checks=[ordered]@{};captures=@();commands=@();visibility=@();journalIntervals=@()
}
function Write-Json([string]$Path,$Value) {
    [IO.File]::WriteAllText($Path,($Value | ConvertTo-Json -Depth 60),$utf8)
    $null = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
}
function Assert-Check([string]$Name,[bool]$Condition) {
    $report.checks[$Name] = $Condition
    if (-not $Condition) { throw "native_data_retest_check_failed:$Name" }
}
function Guard([string]$Stage) {
    Assert-AiNativeConstructionDispatchAllowed -ControlDirectory $controlDirectory -OwnerProcessId $PID -OwnerStartTicks $ownerTicks
    $script:guardIndex++
    $foreground = Wait-AiNativeForegroundReady -ProcessId $script:session.processId -ProcessStartTicks ([long]$script:session.processStartTicks) `
        -DiagnosticPath (Join-Path $OutputDirectory ('foreground-{0:D3}-{1}.json' -f $script:guardIndex,$Stage)) -TimeoutSeconds 3 -StableMilliseconds 100
    $progress = Assert-AiNativeConstructionVisibleProgress -ProcessId $script:session.processId -ProcessStartTicks $script:session.processStartTicks `
        -BridgeDirectory $script:session.bridgeDirectory -PreviousFrame $script:lastFrame
    $script:lastFrame = [long]$progress.frame
    $script:visibleReceipts.Add([pscustomobject]@{stage=$Stage;foreground=$foreground;progress=$progress})
}
function Invoke-Raw([string]$Stage,$Command,[bool]$AllowRejected=$false) {
    Guard ($Stage + '-before')
    $Command.requestId = $runId + '-' + $Stage
    $Command.correlationId = $runId
    $requestPath = Join-Path $OutputDirectory ($Stage + '.request.json')
    Write-Json $requestPath $Command
    [IO.File]::AppendAllText((Join-Path $script:session.bridgeDirectory 'commands.jsonl'),
        (($Command | ConvertTo-Json -Depth 40 -Compress) + [Environment]::NewLine),$utf8)
    $deadline = [DateTime]::UtcNow.AddSeconds($CommandTimeoutSeconds)
    $nextFrameCheck = [DateTime]::UtcNow
    do {
        Assert-AiNativeConstructionDispatchAllowed -ControlDirectory $controlDirectory -OwnerProcessId $PID -OwnerStartTicks $ownerTicks
        $foreground = Get-AiNativeForegroundState $script:session.processId ([long]$script:session.processStartTicks)
        if (-not (Test-AiNativeForegroundState $foreground)) { throw 'native_data_visible_observer_lost_during_command' }
        if ([DateTime]::UtcNow -ge $nextFrameCheck) {
            $progress = Assert-AiNativeConstructionVisibleProgress -ProcessId $script:session.processId -ProcessStartTicks $script:session.processStartTicks `
                -BridgeDirectory $script:session.bridgeDirectory -PreviousFrame $script:lastFrame
            $script:lastFrame = [long]$progress.frame
            $nextFrameCheck = [DateTime]::UtcNow.AddSeconds(1)
        }
        foreach ($line in @(Get-Content -LiteralPath (Join-Path $script:session.bridgeDirectory 'results.jsonl') -Tail 128 -Encoding UTF8)) {
            try { $result = $line | ConvertFrom-Json } catch { continue }
            if ($result.PSObject.Properties.Name -notcontains 'type' -or $result.type -cne 'command_result' -or
                $result.PSObject.Properties.Name -notcontains 'requestId' -or $result.requestId -cne $Command.requestId) { continue }
            Write-Json (Join-Path $OutputDirectory ($Stage + '.bridge-result.json')) $result
            if (-not $result.ok -and -not $AllowRejected) { throw "native_data_bridge_rejected:${Stage}:$($result.message)" }
            $payload = $result.message
            try { $payload = $result.message | ConvertFrom-Json } catch { }
            $receipt = [pscustomobject]@{stage=$Stage;requestId=$Command.requestId;bridge=$result;payload=$payload}
            $script:commands.Add($receipt)
            Guard ($Stage + '-after')
            return $receipt
        }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "native_data_bridge_timeout:$Stage"
}
function Invoke-AdapterRaw([string]$Stage,[string]$Capability,[string]$Method,$Payload,[string]$Access='ReadOnly',[string]$ExpectedStatus='Completed') {
    $command = [ordered]@{cmd='ai_native_invoke';requestId='';correlationId='';contractVersion=[string]$lock.publicContractVersion
        capabilityId=$Capability;capabilityVersion=$(if($Capability -ceq 'session.editor.draft'){'1.6.0'}elseif($Capability -ceq 'data.provenance.readonly'){'2.0.0'}else{'1.0.0'})
        method=$Method;requestedAccess=$Access;allowMutation=($Access -ceq 'SessionDraft');sessionId=[string]$script:session.sessionIds[0]
        payloadJson=($Payload | ConvertTo-Json -Depth 30 -Compress)}
    $receipt = Invoke-Raw $Stage $command ($ExpectedStatus -ceq 'Rejected')
    Assert-Check ($Stage + '-expected-status') ($receipt.payload.status -ceq $ExpectedStatus)
    return $receipt
}
function Query-Data([string]$Stage) {
    # Always audit ALL fields first. A filtered query must not advance a shared
    # cursor past unseen records. Freeze this interval's native high-water mark
    # so the query's own lifecycle cannot make pagination chase a moving target.
    # The first interval starts at zero: initial overflow is never hidden.
    $start = $script:dataCursor
    $cursor = $start
    $cutoff = -1L
    $events = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[long]]::new()
    $interval = [ordered]@{stage=$Stage;afterSequence=$start;throughSequence=$null;epoch=$null;status='pending';pages=@();eventCount=0}
    $report.journalIntervals += $interval
    for ($page = 1; $page -le 8; $page++) {
        $query = @{afterSequence=$cursor;limit=64}
        if ($script:dataEpoch -ne 0) { $query.epoch = $script:dataEpoch }
        $receipt = Invoke-AdapterRaw ($Stage + '-page-' + $page) 'data.provenance.readonly' 'getChanges' $query
        $data = $receipt.payload.outputJson
        $interval.pages += [ordered]@{page=$page;afterSequence=$cursor;earliestSequence=$data.earliestSequence;
            latestSequence=$data.latestSequence;nextAfterSequence=$data.nextAfterSequence;historyGap=$data.historyGap;
            truncated=$data.truncated;lostEvents=$data.lostEvents;oversizeEvents=$data.oversizeEvents;
            invalidUtf8Events=$data.invalidUtf8Events;lastCaptureRejectionReason=$data.lastCaptureRejectionReason;budgets=$data.budgets}
        Assert-Check ($Stage + "-page-$page-schema-v2") ($data.schema -ceq 'ai.native.data_changes.v2')
        Assert-Check ($Stage + "-page-$page-journal-recorded") ($data.status -ceq 'recorded')
        Assert-Check ($Stage + "-page-$page-default-budgets") ($data.budgets.maxEvents -eq 256 -and
            $data.budgets.maxBytes -eq 256*1024 -and $data.budgets.maxValueBytes -eq 1024)
        Assert-Check ($Stage + "-page-$page-no-history-gap") (-not $data.historyGap)
        Assert-Check ($Stage + "-page-$page-no-capture-rejection") ($data.oversizeEvents -eq 0 -and
            $data.invalidUtf8Events -eq 0 -and [string]::IsNullOrEmpty([string]$data.lastCaptureRejectionReason))
        if ($script:dataEpoch -eq 0) { $script:dataEpoch = [long]$data.epoch }
        Assert-Check ($Stage + "-page-$page-same-epoch") ([long]$data.epoch -eq $script:dataEpoch)
        if ($cutoff -lt 0) {
            $cutoff = [long]$data.latestSequence
            $interval.throughSequence = $cutoff
            $interval.epoch = $script:dataEpoch
        }
        foreach ($event in @($data.events)) {
            $sequence = [long]$event.sequence
            if ($sequence -gt $start -and $sequence -le $cutoff) {
                Assert-Check ($Stage + "-unique-$sequence") ($seen.Add($sequence))
                $events.Add($event)
            }
        }
        $next = [long]$data.nextAfterSequence
        Assert-Check ($Stage + "-page-$page-progress") ($next -gt $cursor)
        if ($next -ge $cutoff) {
            # A page may be truncated only beyond the frozen interval. Its
            # receipt is retained; those later records belong to the next audit.
            Assert-Check ($Stage + '-complete-recorded-interval') ($events.Count -eq $cutoff - $start)
            $script:dataCursor = $cutoff
            $interval.eventCount = $events.Count
            $interval.status = 'complete_without_interval_loss'
            Write-Json (Join-Path $OutputDirectory ($Stage + '.interval.json')) $interval
            return [pscustomobject]@{status='recorded';events=$events.ToArray();afterSequence=$start;throughSequence=$cutoff;epoch=$script:dataEpoch}
        }
        Assert-Check ($Stage + "-page-$page-pagination-required") ([bool]$data.truncated)
        $cursor = $next
    }
    throw "native_data_interval_page_budget_exhausted:$Stage"
}
function Assert-TextRoundtrip($Interval) {
    $baselineReceipt = @($script:commands | Where-Object { $_.stage -ceq 'baseline' })
    Assert-Check 'text-baseline-receipt-unique' ($baselineReceipt.Count -eq 1)
    $references = @($Interval.events | Where-Object { $_.field -ceq 'stateReason' -and
        $_.after.type -ceq 'text_evidence' -and $_.after.reference.requestId -ceq ($runId + '-baseline') })
    Assert-Check 'text-baseline-full-body-reference-present' ($references.Count -gt 0)
    $reference = $references[0].after.reference
    $body = [string]$baselineReceipt[0].bridge.message
    $bytes = $utf8.GetBytes($body)
    Assert-Check 'text-body-exceeds-inline-value-budget' ($bytes.Length -gt 1024 -and $bytes.Length -le 256*1024)
    $sourcePath = Join-Path $OutputDirectory 'text-evidence.source-body.txt'
    [IO.File]::WriteAllText($sourcePath,$body,$utf8)
    $sourceSha = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash
    Assert-Check 'text-reference-matches-original-body' ([long]$reference.utf8Bytes -eq $bytes.Length -and
        [string]::Equals([string]$reference.sha256,$sourceSha,[StringComparison]::OrdinalIgnoreCase))
    $receipt = Invoke-AdapterRaw 'read-text-evidence' 'data.provenance.readonly' 'getTextEvidence' `
        @{evidenceId=[string]$reference.evidenceId;maxBytes=256*1024}
    $read = $receipt.payload.outputJson
    Assert-Check 'text-full-read-available' ($read.status -ceq 'available')
    Assert-Check 'text-returned-reference-identical' ($read.reference.evidenceId -ceq $reference.evidenceId -and
        $read.reference.sha256 -ceq $reference.sha256 -and $read.reference.utf8Bytes -eq $reference.utf8Bytes -and
        $read.reference.sessionId -eq $reference.sessionId -and $read.reference.requestId -ceq $reference.requestId)
    Assert-Check 'text-exact-original-string-roundtrip' ([string]::Equals([string]$read.text,$body,[StringComparison]::Ordinal))
    $readPath = Join-Path $OutputDirectory 'text-evidence.readback-body.txt'
    [IO.File]::WriteAllText($readPath,[string]$read.text,$utf8)
    Assert-Check 'text-archived-roundtrip-bytes-and-sha' ((Get-Item -LiteralPath $readPath).Length -eq $bytes.Length -and
        (Get-FileHash -LiteralPath $readPath -Algorithm SHA256).Hash -ceq $sourceSha)
    $report.textEvidenceRoundtrip = [ordered]@{reference=$reference;sourceBodyPath=$sourcePath;readbackBodyPath=$readPath;
        utf8Bytes=$bytes.Length;sha256=$sourceSha;exactStringEqual=$true;verifiedComplete=$true}
    $report.textEvidenceRoundtripVerified = $true
    $report.claims += 'complete native getTextEvidence body readback equals original Bridge message, byte length and SHA-256'
}
function Inspect([string]$Stage) {
    $receipt = Invoke-AdapterRaw $Stage 'session.editor.draft' 'inspectSessionDraft' @{} 'SessionDraft'
    Assert-Check ($Stage + '-same-session') ($receipt.payload.outputJson.sessionId -ceq [string]$script:session.sessionIds[0])
    Write-Json (Join-Path $OutputDirectory ($Stage + '.inspect.json')) $receipt.payload.outputJson
    return $receipt.payload.outputJson
}
function Capture([string]$Stage) {
    Guard ($Stage + '-capture-before')
    $png = Join-Path $OutputDirectory ($Stage + '.png')
    $raw = & $pwsh -NoProfile -ExecutionPolicy Bypass -File $captureBinding -ProcessId $script:session.processId -OutputPath $png
    if ($LASTEXITCODE -ne 0) { throw "native_data_capture_failed:$Stage" }
    $capture = ($raw -join "`n") | ConvertFrom-Json
    # Exact receipt fields and captureArea below are emitted by the installed
    # SDK203 Capture-AiNativeVisibleClient.ps1, not a native scene-only frame.
    Assert-Check ($Stage + '-full-client') ($capture.width -ge 640 -and $capture.height -ge 360 -and
        $capture.schema -ceq 'ai.native.visible_client_capture.v1' -and $capture.processId -eq $script:session.processId -and
        $capture.captureArea -ceq 'physical-display borderless full client' -and
        $capture.imagePath -ceq [IO.Path]::GetFullPath($png) -and $capture.sha256 -ceq (Get-FileHash -LiteralPath $png).Hash)
    Guard ($Stage + '-capture-after')
    $report.captures += $capture
}
function Find-Part($Inspection,[string]$PartId) {
    $found = @($Inspection.parts | Where-Object { $_.partId -ceq $PartId -and $_.alive })
    if ($found.Count -ne 1) { throw "native_data_live_part_not_unique:$PartId" }
    return $found[0]
}
$planPath = Join-Path $OutputDirectory 'fixture.construction-plan.json'
Write-Json $planPath ([ordered]@{planId=$runId;planKind='compound_model';themeId='native-binding-fixture';origin=@(200.0,0.15,200.0)
    parts=@(
        @{partId='fixture-floor';relation='seed';semanticRole='diagnostic-support';colorRole='walkable_floor';size=@(8.0,0.3,8.0);collisionPolicy='solid';traversalRole='support'},
        @{partId='fixture-box';anchorPartId='fixture-floor';relation='support_on_top';semanticRole='diagnostic-target';colorRole='prop_wood';size=@(1.0,1.2,1.0);offset=@(-1.0,0.0,0.0);collisionPolicy='solid'},
        @{partId='fixture-ceiling';anchorPartId='fixture-floor';relation='support_on_top';semanticRole='diagnostic-light-envelope';colorRole='overhead_roof';size=@(8.0,0.3,8.0);offset=@(0.0,4.0,0.0);collisionPolicy='solid'})})
$oldDataEnvironment = [Environment]::GetEnvironmentVariable('DX12_AINATIVE_DATA_CHANGES','Process')
try {
    [Environment]::SetEnvironmentVariable('DX12_AINATIVE_DATA_CHANGES','1','Process')
    Write-Output 'Starting visible independent Construction Host: bounded SDK204 property + data fixture; no Actor/gameplay test.'
    $raw = & $pwsh -NoProfile -ExecutionPolicy Bypass -File $startBinding -Mode Map -AppearanceLighting -ExecutablePath $ExecutablePath -MapPlanPath $planPath `
        -StartupTimeoutSeconds $StartupTimeoutSeconds -SessionPath $sessionPath -ControlDirectory $controlDirectory `
        -OwnerProcessId $PID -OwnerStartTicks $ownerTicks -PublisherToolsRoot $publisherTools
    [IO.File]::WriteAllText((Join-Path $OutputDirectory 'startup.log'),($raw -join "`n"),$utf8)
    if ($LASTEXITCODE -ne 0) { throw 'native_data_controlled_start_failed' }
    $script:session = Get-Content -LiteralPath $sessionPath -Raw -Encoding UTF8 | ConvertFrom-Json
    Assert-Check 'independent-host' ($script:session.constructionHost.runtimeRole -ceq 'independent_construction_host' -and
        -not $script:session.constructionHost.authoredGameLoaded -and $script:session.constructionHost.playerEntity -eq 0)
    $null = Invoke-Raw 'fixed-camera' ([ordered]@{cmd='editor_set_observer_camera';requestId='';correlationId=''
        profile='top_oblique';lookAt=@(200.0,0.7,200.0);distance=5.0;aiIntent='bounded native data binding verification; fixed camera below ceiling'})
    $baseline = Inspect 'baseline'
    $baselineBox = Find-Part $baseline 'fixture-box'
    Capture 'baseline'
    $report.claims += 'baseline same-camera full-client evidence'
    $lifecycle = Query-Data 'initial-all-fields'
    Assert-Check 'bridge-request-lifecycle-real' (@($lifecycle.events | Where-Object { $_.provider -ceq 'AiRequestLifecycleRegistry' -and
        $_.domain -ceq 'RequestLifecycle' -and $_.field -ceq 'state' -and $_.objectId.StartsWith('bridge:') }).Count -gt 0)
    $report.claims += 'bounded real Bridge lifecycle query without recorded loss'
    Assert-TextRoundtrip $lifecycle
    $null = Query-Data 'after-text-read-all-fields'
    $beforeCreateCapture = 'baseline'
    if (-not $PropertyOnly) {
    $placed = Invoke-AdapterRaw 'place-probe' 'session.editor.draft' 'placeTemporaryBox' `
        @{displayName='Native Data Undo Probe';position=@(201.5,0.9,201.5);scale=@(1.0,1.2,1.0)} 'SessionDraft'
    $afterPlace = Inspect 'after-place'
    Assert-Check 'owned-extra-box-created' ($afterPlace.liveEntityCount -eq $baseline.liveEntityCount + 1)
    Capture 'after-place'
    $null = Query-Data 'after-place-all-fields'
    $null = Invoke-AdapterRaw 'undo-probe' 'session.editor.draft' 'undoSessionEdit' @{} 'SessionDraft'
    $undone = Inspect 'undone'
    $undoBox = Find-Part $undone 'fixture-box'
    Assert-Check 'owned-undo-restores-count' ($undone.liveEntityCount -eq $baseline.liveEntityCount)
    Assert-Check 'undo-rebuild-new-entity-identity' ($undoBox.entityId -ne $baselineBox.entityId -or $undoBox.entityGeneration -ne $baselineBox.entityGeneration)
    $undoLife = Query-Data 'undo-all-fields'
    $undoEntity = @($undoLife.events | Where-Object { $_.provider -ceq 'EcsWorld' -and $_.domain -ceq 'ECS.Entity' -and
        $_.requestId -ceq ($runId+'-undo-probe') -and $_.field -ceq 'alive' -and $_.after.type -ceq 'bool' })
    Assert-Check 'undo-real-destroy-and-create' (@($undoEntity | Where-Object { -not $_.after.value }).Count -gt 0 -and
        @($undoEntity | Where-Object { $_.after.value }).Count -gt 0)
    Capture 'undone'
    $null = Invoke-AdapterRaw 'redo-probe' 'session.editor.draft' 'redoSessionEdit' @{} 'SessionDraft'
    $redone = Inspect 'redone'
    $redoBox = Find-Part $redone 'fixture-box'
    Assert-Check 'owned-redo-restores-extra-box' ($redone.liveEntityCount -eq $afterPlace.liveEntityCount)
    Assert-Check 'redo-rebuild-new-entity-identity' ($redoBox.entityId -ne $undoBox.entityId -or $redoBox.entityGeneration -ne $undoBox.entityGeneration)
    Capture 'redone'
    $report.visibleUndoRedoVerified = $true
    $report.claims += 'owned session Undo/Redo identity'
    $null = Query-Data 'redo-all-fields'
    $beforeCreateCapture = 'redone'
    } else {
        $redone = $baseline
        $redoBox = $baselineBox
    }
    # Appearance creates the light; the separate optional property component
    # below edits that same native entity without clearing/rebuilding the Draft.
    $lightFloor = Find-Part $redone 'fixture-floor'
    $lightCeiling = Find-Part $redone 'fixture-ceiling'
    Assert-Check 'point-light-enabled-from-baseline' ([bool]$baseline.lightingGlobals.enabled -and
        [Math]::Abs([double]$baseline.lightingGlobals.intensityScale - 1.0) -lt 0.0001)
    Assert-Check 'point-light-absent-before-create' (@($redone.parts | Where-Object {
        $_.PSObject.Properties.Name -contains 'actualPointLight' }).Count -eq 0)
    $lightIntensity = 20.0
    # Reuse the just-captured redone view rather than taking an identical extra
    # screenshot. Only the published light create below changes this fixture.
    $lightPayload = [ordered]@{schema='ai.native.room_appearance.v1';expectedDocumentRevision=$redone.documentRevision;surfaces=@();lights=@(
        [ordered]@{lightId='fixture-native-light';anchorPartId='fixture-floor';anchorBindingIdentity=$lightFloor.bindingIdentity;
            supportPartId='fixture-floor';supportBindingIdentity=$lightFloor.bindingIdentity;
            ceilingPartId='fixture-ceiling';ceilingBindingIdentity=$lightCeiling.bindingIdentity;
            heightAboveAnchorMeters=1.5;colorLinear=@(1.0,0.8,0.6);radiusMeters=1.4;intensityRelative=$lightIntensity;castShadows=$false})}
    $createdLight = Invoke-AdapterRaw 'create-light' 'session.editor.draft' 'applyRoomAppearance' $lightPayload 'SessionDraft'
    Assert-Check 'one-session-light-created' ($createdLight.payload.outputJson.lightCount -eq 1 -and
        -not $createdLight.payload.outputJson.geometryMutated -and -not $createdLight.payload.outputJson.productionContentMutated)
    $lit = Inspect 'light-created'
    $lightPart = Find-Part $lit 'fixture-native-light'
    Assert-Check 'point-light-real-component-readback' ($lit.liveEntityCount -eq $redone.liveEntityCount + 1 -and
        $lightPart.PSObject.Properties.Name -contains 'actualPointLight' -and $lightPart.actualPointLight.enabled -and
        [Math]::Abs([double]$lightPart.actualPointLight.intensityRelative - $lightIntensity) -lt 0.0001 -and
        [Math]::Abs([double]$lightPart.actualPointLight.radiusMeters - 1.4) -lt 0.0001 -and -not $lightPart.hasCollider)
    Assert-Check 'point-light-native-render-submitted' ([bool]$lightPart.actualPointLight.submitted -and
        [long]$lightPart.actualPointLight.lightingFrameId -gt [long]$redone.lightingFrameId)
    $lightInterval = Query-Data 'light-create-all-fields'
    $lightEvents = @($lightInterval.events | Where-Object { $_.provider -ceq 'EcsWorld' -and $_.domain -ceq 'ECS.PointLight' -and
        $_.field -ceq 'intensity' -and $_.requestId -ceq ($runId+'-create-light') -and
        $_.objectId.EndsWith((':entity:' + $lightPart.entityId + ':generation:' + $lightPart.entityGeneration)) })
    Assert-Check 'point-light-real-created-intensity-event' ($lightEvents.Count -eq 1 -and
        $lightEvents[0].before.type -ceq 'unknown' -and $lightEvents[0].before.reason -ceq 'component_absent' -and
        $lightEvents[0].after.type -ceq 'double' -and [Math]::Abs([double]$lightEvents[0].after.value - $lightIntensity) -lt 0.0001)
    Assert-Check 'point-light-no-inferred-cause' (-not [bool]$lightEvents[0].causeLinkRecorded -and $lightEvents[0].causeKind -ceq 'unknown')
    Capture 'after-light-create'
    $report.pointLightCreation = [ordered]@{entityId=$lightPart.entityId;entityGeneration=$lightPart.entityGeneration;
        requestId=($runId+'-create-light');before='component_absent';afterIntensity=$lightIntensity;
        eventSequence=$lightEvents[0].sequence;nativeSubmitted=$true;beforeCapturePath=(Join-Path $OutputDirectory ($beforeCreateCapture+'.png'));
        afterCapturePath=(Join-Path $OutputDirectory 'after-light-create.png');sameCameraCommandPath=(Join-Path $OutputDirectory 'fixed-camera.request.json');
        sameEntityIntensityMutationVerified=$false;pixelLevelLightingCausalityVerified=$false}
    $report.visiblePointLightCreationVerified = $true
    $report.claims += 'real PointLight creation: component_absent to intensity 20, matching same-session entity/component readback and native submission; fixed-camera screenshots retained'
    $editPayload = [ordered]@{schema='ai.native.editor_point_light_edit.v1';allowMutation=$true;
        expectedDocumentRevision=$lit.documentRevision;partId='fixture-native-light';bindingIdentity=$lightPart.bindingIdentity;
        colorLinear=@(1.0,0.8,0.6);radiusMeters=1.4;intensityRelative=0.0;enabled=$true;castShadows=$false}
    $edited = Invoke-AdapterRaw 'edit-light' 'editor.property.session' 'setPointLight' $editPayload 'SessionDraft'
    $editedDraft = Inspect 'light-edited'
    $editedLight = Find-Part $editedDraft 'fixture-native-light'
    Assert-Check 'property-same-native-entity-and-owner' ($editedLight.entityId -eq $lightPart.entityId -and
        $editedLight.entityGeneration -eq $lightPart.entityGeneration -and $editedLight.ownershipToken -eq $lightPart.ownershipToken)
    Assert-Check 'property-actual-intensity-changed' ($editedLight.actualPointLight.intensityRelative -eq 0 -and
        $edited.payload.outputJson.changed -and $edited.payload.outputJson.patchSameEntity -and
        $editedDraft.undoCount -eq $lit.undoCount + 1 -and $editedDraft.documentRevision -eq $lit.documentRevision + 1)
    $patchInterval = Query-Data 'light-edit-all-fields'
    $patchEvents = @($patchInterval.events | Where-Object { $_.provider -ceq 'EcsWorld' -and
        $_.domain -ceq 'ECS.PointLight' -and $_.field -ceq 'intensity' -and $_.requestId -ceq ($runId+'-edit-light') })
    Assert-Check 'property-authoritative-before-after-trace' ($patchEvents.Count -eq 1 -and
        $patchEvents[0].before.type -ceq 'double' -and $patchEvents[0].before.value -eq 20 -and
        $patchEvents[0].after.type -ceq 'double' -and $patchEvents[0].after.value -eq 0 -and
        $patchEvents[0].objectId.EndsWith((':entity:'+$lightPart.entityId+':generation:'+$lightPart.entityGeneration)))
    Capture 'after-light-edit'
    $editPayload.expectedDocumentRevision = $editedDraft.documentRevision
    $noop = Invoke-AdapterRaw 'noop-light' 'editor.property.session' 'setPointLight' $editPayload 'SessionDraft'
    $noopDraft = Inspect 'light-noop'
    Assert-Check 'property-noop-zero-write-history' (-not $noop.payload.outputJson.changed -and
        -not $noop.payload.projectRuntimeMutated -and $noopDraft.documentRevision -eq $editedDraft.documentRevision -and
        $noopDraft.undoCount -eq $editedDraft.undoCount -and $noopDraft.redoCount -eq $editedDraft.redoCount)
    $noopInterval = Query-Data 'light-noop-all-fields'
    Assert-Check 'property-noop-no-ecs-field-event' (@($noopInterval.events | Where-Object {
        $_.provider -ceq 'EcsWorld' -and $_.requestId -ceq ($runId+'-noop-light') }).Count -eq 0)
    $null = Invoke-AdapterRaw 'undo-light' 'session.editor.draft' 'undoSessionEdit' @{} 'SessionDraft'
    $undoLightDraft = Inspect 'light-undo'
    $undoLight = Find-Part $undoLightDraft 'fixture-native-light'
    Assert-Check 'property-undo-real-restored-value-and-new-binding' ($undoLight.actualPointLight.intensityRelative -eq 20 -and
        $undoLight.bindingIdentity -cne $editedLight.bindingIdentity -and $undoLight.ownershipToken -eq $lightPart.ownershipToken)
    $null = Query-Data 'light-undo-all-fields'
    $editPayload.expectedDocumentRevision = $undoLightDraft.documentRevision
    $stale = Invoke-AdapterRaw 'stale-light' 'editor.property.session' 'setPointLight' $editPayload 'SessionDraft' 'Rejected'
    Assert-Check 'property-stale-binding-fails-closed' ($stale.payload.errorCode -ceq 'editor_property_stale_binding' -and
        -not $stale.payload.projectRuntimeMutated)
    $staleDraft = Inspect 'light-stale-rejected'
    Assert-Check 'property-reject-preserves-history-and-actual-value' ($staleDraft.documentRevision -eq $undoLightDraft.documentRevision -and
        $staleDraft.undoCount -eq $undoLightDraft.undoCount -and $staleDraft.redoCount -eq $undoLightDraft.redoCount -and
        (Find-Part $staleDraft 'fixture-native-light').actualPointLight.intensityRelative -eq 20)
    $null = Query-Data 'light-stale-all-fields'
    $null = Invoke-AdapterRaw 'redo-light' 'session.editor.draft' 'redoSessionEdit' @{} 'SessionDraft'
    $redoLightDraft = Inspect 'light-redo'
    $redoLight = Find-Part $redoLightDraft 'fixture-native-light'
    Assert-Check 'property-redo-real-restored-value' ($redoLight.actualPointLight.intensityRelative -eq 0 -and
        $redoLight.bindingIdentity -cne $undoLight.bindingIdentity -and $redoLight.ownershipToken -eq $lightPart.ownershipToken)
    $null = Query-Data 'light-redo-all-fields'
    $report.visiblePointLightIntensityMutationVerified = $true
    $report.visibleUndoRedoVerified = $true
    $report.pointLightIntensityMutationStatus = 'passed_same_entity_write_with_real_editor_undo_redo'
    $report.pointLightEdit = [ordered]@{requestId=($runId+'-edit-light');ownershipToken=$lightPart.ownershipToken;
        entityId=$lightPart.entityId;entityGeneration=$lightPart.entityGeneration;beforeIntensity=20;afterIntensity=0;
        eventSequence=$patchEvents[0].sequence;patchSameEntity=$true;undoRedoRebuildsEntity=$true;
        undoIntensity=20;redoIntensity=0;noOpZeroWrite=$true;staleBindingRejected=$true;
        fixtureRebakeLiveVerified=$false;pixelLevelLightingCausalityVerified=$false;
        beforeCapturePath=(Join-Path $OutputDirectory 'after-light-create.png');afterCapturePath=(Join-Path $OutputDirectory 'after-light-edit.png')}
    $report.claims += 'public setPointLight: same-entity intensity 20 to 0, true before/after trace, no-op zero write, real Undo/Redo and stale-binding rejection'
    $redoBox = Find-Part $redoLightDraft 'fixture-box'
    # A real pose-only light edit must preserve all unrelated light parameters.
    # It uses the legacy human Editor path only after owned history assertions.
    $lightPosition = @(([double]$redoLight.position[0]+0.1),[double]$redoLight.position[1],[double]$redoLight.position[2])
    $null = Invoke-Raw 'move-light-preserve' ([ordered]@{cmd='editor_set_temporary_object_transform';requestId='';correlationId='';
        allowMutation=$true;entityId=[uint32]$redoLight.entityId;position=$lightPosition})
    $poseOnlyDraft = Inspect 'light-pose-only'
    $poseOnlyLight = Find-Part $poseOnlyDraft 'fixture-native-light'
    Assert-Check 'pose-only-edit-preserves-light-parameters' ($poseOnlyLight.entityId -eq $redoLight.entityId -and
        $poseOnlyLight.entityGeneration -eq $redoLight.entityGeneration -and $poseOnlyLight.actualPointLight.intensityRelative -eq 0 -and
        [Math]::Abs([double]$poseOnlyLight.actualPointLight.radiusMeters-1.4) -lt 0.0001 -and $poseOnlyLight.actualPointLight.enabled -and
        -not $poseOnlyLight.actualPointLight.castShadows -and
        [Math]::Abs([double]$poseOnlyLight.actualPointLight.colorLinear[1]-0.8) -lt 0.0001)
    $poseOnlyInterval = Query-Data 'light-pose-only-all-fields'
    Assert-Check 'pose-only-edit-has-no-unintended-light-field-write' (@($poseOnlyInterval.events | Where-Object {
        $_.domain -ceq 'ECS.PointLight' -and $_.requestId -ceq ($runId+'-move-light-preserve') }).Count -eq 0)
    # Legacy editor mutation is deliberately LAST: it marks external history.
    # Do not use a subsequent owned Undo to pretend it belongs to Session history.
    $movedX = [double]$redoBox.position[0] + 2.0
    $moveCommand = [ordered]@{cmd='editor_set_temporary_object_transform';requestId='';correlationId='';allowMutation=$true
        entityId=[uint32]$redoBox.entityId;position=@($movedX,[double]$redoBox.position[1],[double]$redoBox.position[2])}
    $moveResult = Invoke-Raw 'move-box' $moveCommand
    Assert-Check 'actual-legacy-transform-command-recognized' ([string]$moveResult.bridge.message -like 'temporary editor transform set entityId=*')
    $moved = Inspect 'moved'
    $movedBox = Find-Part $moved 'fixture-box'
    Assert-Check 'actual-transform-moved' ([Math]::Abs([double]$movedBox.position[0] - $movedX) -lt 0.0001)
    $transform = Query-Data 'move-all-fields'
    $moveEvents = @($transform.events | Where-Object { $_.provider -ceq 'EcsWorld' -and $_.domain -ceq 'ECS.Transform' -and
        $_.field -ceq 'position.x' -and $_.requestId -ceq ($runId+'-move-box') -and $_.before.type -ceq 'double' -and $_.after.type -ceq 'double' -and
        [Math]::Abs([double]$_.before.value-[double]$redoBox.position[0]) -lt 0.0001 -and
        [Math]::Abs([double]$_.after.value-$movedX) -lt 0.0001 })
    Assert-Check 'real-before-after-transform-event' ($moveEvents.Count -eq 1)
    Assert-Check 'no-inferred-cause' (-not [bool]$moveEvents[0].causeLinkRecorded -and $moveEvents[0].causeKind -ceq 'unknown')
    Capture 'moved'
    $report.visibleTransformWriteVerified = $true
    $report.claims += 'real transform before/after with explicit unknown cause'
    $report.status = 'passed_bounded_native_binding_retest'
} catch {
    $report.error = $_.Exception.Message
    $report.status = 'failed'
} finally {
    $cleanupOwnership = $null
    try {
        if (Test-Path -LiteralPath $sessionPath) {
            $owned = Get-Content -LiteralPath $sessionPath -Raw -Encoding UTF8 | ConvertFrom-Json
            $cleanupOwnership = $owned
            if ($owned.schema -ceq 'ai.native.isekai.construction_showcase_session.v1') {
                $report.cleanup = Stop-AiNativeControlledConstructionSession -SessionPath $sessionPath -AdapterInvokePath $adapterBinding `
                    -ExpectedProcessId ([int]$owned.processId) -ExpectedStartTicks ([string]$owned.processStartTicks)
                if (-not $report.cleanup.nativeZeroResidueVerified -or -not $report.cleanup.stopConfirmed) { throw 'native_data_cleanup_unverified' }
            } elseif ($owned.schema -ceq 'ai.native.controlled_construction_prelaunch.v1') {
                $report.cleanup = Confirm-AiNativeConstructionNotStartedOwnership -Ownership $owned -SessionPath $sessionPath `
                    -ControlDirectory $controlDirectory -OwnerProcessId $PID -OwnerStartTicks $ownerTicks
            } else { throw 'native_data_cleanup_ownership_unresolved' }
        } else { $report.cleanup = @{status='not_started';processStarted=$false;nativeZeroResidueVerified=$null} }
    } catch {
        $report.cleanupError = $_.Exception.Message
        $report.status = 'failed_cleanup_unresolved'
    } finally {
        # A rejected Construction Plan can leave a live Host but no draft
        # Session. Keep its real Rejected/session_not_found cleanup receipts
        # even when the official clear validator correctly refuses them.
        # Evidence retention is not a replacement for verified cleanup.
        try {
            if ($null -ne $cleanupOwnership -and $cleanupOwnership.schema -ceq 'ai.native.isekai.construction_showcase_session.v1') {
                $bridgeRoot = [IO.Path]::GetFullPath([string]$cleanupOwnership.bridgeDirectory).TrimEnd('\','/')
                $allowedBridgeRoot = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'Res/AiBridge/Live')).TrimEnd('\','/') + '\'
                if (-not $bridgeRoot.StartsWith($allowedBridgeRoot,[StringComparison]::OrdinalIgnoreCase)) {
                    throw 'native_data_cleanup_evidence_bridge_path_outside_owned_live_root'
                }
                foreach ($name in @('commands.jsonl','results.jsonl','lifecycles.jsonl','observe.jsonl','session.json')) {
                    $source = Join-Path $bridgeRoot $name
                    if (Test-Path -LiteralPath $source -PathType Leaf) {
                        $destination = Join-Path $OutputDirectory ('bridge-' + $name)
                        Copy-Item -LiteralPath $source -Destination $destination -ErrorAction Stop
                        $report.cleanupEvidence += [ordered]@{source=$source;archivePath=$destination;
                            sha256=(Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash}
                    }
                }
                Write-Json (Join-Path $OutputDirectory 'cleanup-ownership.snapshot.json') $cleanupOwnership
            }
        } catch {
            $report.cleanupEvidenceError = $_.Exception.Message
            if ($report.status -cne 'failed_cleanup_unresolved') { $report.status = 'failed_evidence_archive_unresolved' }
        }
    }
    [Environment]::SetEnvironmentVariable('DX12_AINATIVE_DATA_CHANGES',$oldDataEnvironment,'Process')
    $report.commands = $script:commands.ToArray()
    $report.visibility = $script:visibleReceipts.ToArray()
    Write-Json (Join-Path $OutputDirectory 'visible-data-binding.report.json') $report
}
[ordered]@{status=$report.status;reportPath=(Join-Path $OutputDirectory 'visible-data-binding.report.json');error=$report.error;
    cleanupError=$report.cleanupError;cleanupEvidenceError=$report.cleanupEvidenceError} | ConvertTo-Json
if ($report.status -cne 'passed_bounded_native_binding_retest') { exit 1 }

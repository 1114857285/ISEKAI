param([Parameter(Mandatory)][string]$SessionPath)

$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$inv=[Globalization.CultureInfo]::InvariantCulture
$expectedPoints='before_sim,after_sim,before_character,after_character'

function Read-Fields([string]$line) {
    $fields=@{}
    foreach($m in [regex]::Matches($line,'(\w+)=(\S+)')) {
        $key=$m.Groups[1].Value
        if($fields.ContainsKey($key)){throw "Duplicate field $key"}
        $fields.Add($key,$m.Groups[2].Value)
    }
    $fields
}
function Add-Unique($table,$key,$row) {
    if($table.ContainsKey($key)){throw "Duplicate record for $key"}
    $table.Add($key,$row)
}
function Quantile([double[]]$values,[double]$p) {
    if(!$values.Count){return $null}
    [array]::Sort($values)
    $values[[int][math]::Ceiling($p*$values.Count)-1]
}

$peerHeader=$null; $peerFooter=$null; $peerThread=0; $hz=0L; $lastPeer=0L
$peer=[Collections.Generic.List[object]]::new()
foreach($line in [IO.File]::ReadLines((Resolve-Path (Join-Path $SessionPath 'peer.log')))) {
    if($line.StartsWith('[CloudbreakPeerStart] ')) {
        if($peerHeader){throw 'Duplicate peer start'}
        $peerHeader=Read-Fields $line
        $hz=[long]$peerHeader.qpcHz
        $peerThread=[uint32]$peerHeader.thread
        $lastPeer=[long]$peerHeader.startQpc
        if($hz -le 0 -or !$peerThread -or $lastPeer -le 0 -or $peerHeader.periodMs -ne '40' -or
            $peerHeader.iterations -ne '8192' -or $peerHeader.checksum -ne '38c8688c'){throw 'Wrong peer identity'}
    } elseif($line.StartsWith('[CloudbreakPeerReference] ')) {
        $m=Read-Fields $line
        $begin=[long]$m.beginQpc; $end=[long]$m.endQpc
        if(!$peerHeader -or $peerFooter -or [int]$m.seq -ne $peer.Count+1 -or $begin -le $lastPeer -or $end -le $begin -or
            [uint32]$m.thread -ne $peerThread -or $m.checksum -ne '38c8688c' -or $m.valid -ne '1') {throw "Invalid peer row $($m.seq)"}
        $peer.Add([pscustomobject]@{seq=[int]$m.seq;begin=$begin;end=$end;ms=($end-$begin)*1000.0/$hz;
            coreBegin=[uint32]$m.coreBegin;coreEnd=[uint32]$m.coreEnd;cycles=if($m.cycleValid -eq '1'){[uint64]$m.cycles}else{$null}})
        $lastPeer=$end
    } elseif($line.StartsWith('[CloudbreakPeerEnd] ')) {
        if($peerFooter){throw 'Duplicate peer end'}
        $peerFooter=Read-Fields $line
    }
}
if(!$peerHeader -or !$peerFooter -or !$peer.Count -or [int]$peerFooter.count -ne $peer.Count -or
    $peerFooter.invalid -ne '0' -or [long]$peerFooter.endQpc -le $lastPeer){throw 'Peer run is not complete'}

$refs=@{}; $cpu=@{}; $gpu=@{}; $world=@{}; $gpuFooter=$null
foreach($line in [IO.File]::ReadLines((Resolve-Path (Join-Path $SessionPath 'stdout.log')))) {
    if($line -match '^\[(CloudbreakFixedReference|IsekaiMapCpuFrame|IsekaiMapGpuFrame|CloudbreakPerfFrame)\] frame=(\d+)') {
        $kind=$Matches[1]; $key=[long]$Matches[2]; $fields=Read-Fields $line
        switch($kind) {
            'CloudbreakFixedReference' {
                if(!$refs.ContainsKey($key)){$refs[$key]=[Collections.Generic.List[object]]::new()}
                $refs[$key].Add($fields)
            }
            'IsekaiMapCpuFrame' { Add-Unique $cpu $key $fields }
            'IsekaiMapGpuFrame' { Add-Unique $gpu $key $fields }
            'CloudbreakPerfFrame' { Add-Unique $world $key $fields }
        }
    } elseif($line.StartsWith('[IsekaiMapGpuFrameEnd] ')) {
        if($gpuFooter){throw 'Duplicate GPU end'}
        $gpuFooter=$line
    }
}

$rows=[Collections.Generic.List[object]]::new()
$excluded=[Collections.Generic.List[object]]::new()
$lastFrameEnd=0L; $nextPeer=0; $gameThread=$null; $visit=$null; $round=$null
foreach($key in ($refs.Keys | Sort-Object)) {
    $samples=$refs[$key]; $c=$cpu[$key]; $b=$world[$key]; $g=$gpu[$key]
    if(!$c -or !$b -or $samples.Count -lt 4){$excluded.Add($key);continue}
    if(($samples.point -join ',') -ne $expectedPoints -or $b.phaseBegin -ne 'fighting' -or $b.phaseEnd -ne 'fighting'){throw "Unbound sample frame $key"}
    $first=$samples[0]; $begin=[long]$first.frameBeginQpc; $end=[long]$first.frameEndQpc
    if($null -eq $gameThread){$gameThread=$first.thread; $visit=$first.visit; $round=$first.round}
    $elapsed=($end-$begin)*1000.0/$hz; $cpuMs=[double]::Parse($c.cpuMs,$inv)
    if($begin -le 0 -or $end -le $begin -or $begin -lt $lastFrameEnd -or [math]::Abs($elapsed-$cpuMs) -gt .000006 -or
        $c.visitBegin -ne $visit -or $c.visitEnd -ne $visit -or $b.roundBegin -ne $round -or $b.roundEnd -ne $round){throw "Frame bounds or identity mismatch $key"}
    $lastFrameEnd=$end; $previous=$begin; $samplesMs=[Collections.Generic.List[double]]::new()
    foreach($m in $samples) {
        $mb=[long]$m.beginQpc; $me=[long]$m.endQpc; $ticks=$me-$mb
        if([long]$m.qpcHz -ne $hz -or [long]$m.frameBeginQpc -ne $begin -or [long]$m.frameEndQpc -ne $end -or
            $m.visit -ne $visit -or $m.round -ne $round -or $m.thread -ne $gameThread -or $m.valid -ne '1' -or
            $m.checksum -ne '38c8688c' -or $m.iterations -ne '8192' -or $mb -lt $previous -or $me -gt $end -or $ticks -le 0 -or
            $ticks -ne [long]$m.wallTicks -or [math]::Abs($ticks*1000.0/$hz-[double]::Parse($m.wallMs,$inv)) -gt .000001) {throw "Invalid QPC sample $key/$($m.point)"}
        $samplesMs.Add($ticks*1000.0/$hz); $previous=$me
    }
    if($g -and ($g.visitBegin -ne $visit -or $g.visitEnd -ne $visit)){throw "Foreign GPU frame $key"}
    while($nextPeer -lt $peer.Count -and $peer[$nextPeer].begin -le $begin+1L){++$nextPeer}
    $inside=[Collections.Generic.List[object]]::new()
    $overlap=0
    while($nextPeer -lt $peer.Count -and $peer[$nextPeer].end -lt $end-1L) {
        $p=$peer[$nextPeer]
        foreach($m in $samples) {
            if($p.begin -lt ([long]$m.endQpc)-1L -and $p.end -gt ([long]$m.beginQpc)+1L){++$overlap}
        }
        $inside.Add($p); ++$nextPeer
    }
    $rows.Add([pscustomobject]@{frame=$key;cpuMs=$cpuMs;gpuMs=if($g){[double]::Parse($g.gpuMs,$inv)}else{$null};
        seats=[int]$b.ladderSeats;kind=$first.kind;gameMs=$samplesMs.ToArray();gameCores=@($samples.coreBegin | ForEach-Object {[uint32]$_});
        refsOverlapCount=$overlap;peer=$inside.ToArray()})
}

$fast=@($rows | Where-Object {$_.cpuMs -le 22.2})
$slow=@($rows | Where-Object {$_.cpuMs -ge 80.0})
$fastPeer=@($fast | ForEach-Object {$_.peer} | ForEach-Object {$_.ms})
$slowPeer=@($slow | ForEach-Object {$_.peer} | ForEach-Object {$_.ms})
$fastGame95=Quantile @($fast | ForEach-Object {$_.gameMs}) .95
$fastPeer95=Quantile $fastPeer .95
$common=@()
if($null -ne $fastGame95 -and $null -ne $fastPeer95) {
    $common=@($slow | Where-Object {
        @($_.gameMs | Where-Object {$_ -ge 4*$fastGame95}).Count -eq 4 -and
        @($_.peer | Where-Object {$_.ms -ge 4*$fastPeer95}).Count -gt 0
    })
}
[ordered]@{peerPid=[int]$peerHeader.pid; peerThread=$peerThread; gameThread=$gameThread; qpcHz=$hz; visit=$visit; round=$round;
    peerTotal=$peer.Count; peerFirstQpc=[long]$peerHeader.startQpc;peerLastQpc=[long]$peerFooter.endQpc;
    completeFrames=$rows.Count; excludedFrames=$excluded.ToArray(); gpuFooter=$gpuFooter;
    pairedGameGpuFrames=@($rows | Where-Object {$null -ne $_.gpuMs}).Count;
    fastFrames=$fast.Count;fastGameP95ms=$fastGame95;fastPeerCount=$fastPeer.Count;fastPeerP95ms=$fastPeer95;
    slowFrames=$slow.Count;slowFramesWithPeer=@($slow | Where-Object {$_.peer.Length -gt 0}).Count;
    slowPeerCount=$slowPeer.Count;slowPeerP95ms=(Quantile $slowPeer .95);
    bothAbove4xFrames=@($common | ForEach-Object {$_.frame}); slowSamples=$slow; definition='Strict containment in sampled frames with a 1 QPC tick edge guard; exact bracket overlap is separate.'} | ConvertTo-Json -Depth 8

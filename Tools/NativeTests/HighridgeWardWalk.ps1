# Called only by the owned visible ordinary-arena diagnostic.
# The actor uses normal movement for each leg; no teleport, free camera,
# movement fallback or reopening a session after a visibility failure.
function New-HighridgeWardWalk($player, [long]$visit, [string]$nativeSession,[string]$wing='east',[switch]$BarracksOnly) {
    $p=$player.position
    $valid=$player.alive -and $player.grounded -and $p.Count -eq 3
    if ($wing -eq 'front') {
        $valid=$valid -and [math]::Abs($p[0]-8115.48) -le .80 -and [math]::Abs($p[2]+38.0) -le .80
    } else {
        $valid=$valid -and [math]::Abs($p[0]-8114.58) -le .60 -and
            [math]::Abs($p[1]-2.4) -le .12 -and [math]::Abs($p[2]-12.0) -le .60
    }
    if (!$valid) { throw 'Highridge did not publish the expected ordinary grounded spawn.' }
    # Local X is relative to 8120. Y bands distinguish stairs and deck; soft
    # ground is accepted from native grounding instead of baking test heights.
    $marks=if ($wing -eq 'west') { @(
        @{id='reserve-shoulder'; x=-7.45; z=12.0},
        @{id='behind-reserves'; x=-7.45; z=24.20},
        @{id='west-cross-midpoint'; x=-19.0; z=24.20},
        @{id='west-cross-lane'; x=-31.9; z=24.20},
        @{id='west-barracks-lane'; x=-31.9; z=40.0},
        @{id='west-stair-approach'; x=-35.5; z=45.0},
        @{id='west-stair-foot'; x=-42.6; z=45.0; capture=$true},
        @{id='west-stair-rise'; x=-46.2; z=45.0; low=2.6; high=4.8},
        @{id='west-stair-upper'; x=-50.9; z=45.0; low=5.25; high=7.4},
        @{id='west-wall-landing'; x=-55.6; z=45.0; low=8.25; high=8.54},
        @{id='west-rampart'; x=-55.6; z=50.3; low=8.25; high=8.54; capture=$true},
        @{id='return-west-landing'; x=-55.6; z=45.0; low=8.25; high=8.54},
        @{id='west-stair-descend'; x=-50.9; z=45.0; low=5.25; high=7.4},
        @{id='west-stair-return'; x=-42.6; z=45.0},
        @{id='barracks-lane-turn'; x=-31.9; z=43.0},
        @{id='barracks-east-apron'; x=-31.9; z=33.0},
        @{id='barracks-east-door'; x=-36.0; z=33.0; low=2.71; high=2.92},
        @{id='barracks-interior'; x=-41.0; z=33.0; low=2.71; high=2.92; capture=$true},
        @{id='barracks-south-sill'; x=-41.0; z=21.52; low=2.71; high=2.92},
        @{id='barracks-south-yard'; x=-41.0; z=19.0; capture=$true}
    ) } elseif ($wing -eq 'east') { @(
        @{id='reserve-shoulder'; x=-7.45; z=12.0},
        @{id='behind-reserves'; x=-7.45; z=24.20},
        @{id='keep-east-turn'; x=8.6; z=24.20},
        @{id='keep-east-lane'; x=8.6; z=35.0},
        @{id='rear-cross-street'; x=8.6; z=47.0},
        @{id='east-yard'; x=24.0; z=47.0},
        @{id='stair-approach'; x=38.4; z=48.0},
        @{id='east-stair-foot'; x=42.75; z=48.0},
        @{id='east-stair-rise'; x=46.2; z=48.0; low=2.60; high=4.80},
        @{id='east-stair-upper'; x=50.9; z=48.0; low=5.25; high=7.40},
        @{id='east-wall-landing'; x=55.6; z=48.0; low=8.25; high=8.54},
        @{id='east-rampart'; x=55.6; z=54.6; low=8.25; high=8.54; capture=$true},
        @{id='return-wall-landing'; x=55.6; z=48.0; low=8.25; high=8.54},
        @{id='east-stair-descend'; x=50.9; z=48.0; low=5.25; high=7.40},
        @{id='east-stair-return'; x=42.7; z=48.0},
        @{id='forge-approach-turn'; x=33.5; z=47.0},
        @{id='forge-west-apron'; x=33.5; z=36.0},
        @{id='forge-west-door'; x=37.6; z=36.0; low=2.22; high=2.51},
        @{id='forge-interior'; x=41.7; z=36.0; low=2.27; high=2.53; capture=$true},
        @{id='forge-south-sill'; x=42.0; z=30.45; low=2.23; high=2.55},
        @{id='forge-south-yard'; x=42.0; z=28.70; capture=$true}
    ) } elseif ($wing -eq 'rear') { @(
        @{id='reserve-shoulder'; x=-7.45; z=12.0},
        @{id='behind-reserves'; x=-7.45; z=24.20},
        @{id='rear-west-turn'; x=-19.0; z=24.20},
        @{id='rear-west-lane'; x=-19.0; z=36.0},
        @{id='rear-west-court'; x=-19.0; z=46.8},
        @{id='kitchen-lane'; x=-29.0; z=47.5},
        @{id='kitchen-south-apron'; x=-29.0; z=54.0},
        @{id='kitchen-south-entry'; x=-29.0; z=58.4; low=3.2; high=3.36},
        @{id='kitchen-workroom'; x=-28.1; z=62.0; low=3.2; high=3.36; capture=$true},
        @{id='kitchen-larder'; x=-23.4; z=62.0; low=3.2; high=3.36; capture=$true},
        @{id='kitchen-east-yard'; x=-17.6; z=62.0},
        @{id='hall-west-apron'; x=-10.4; z=62.2},
        @{id='hall-west-entry'; x=-6.4; z=62.2; low=3.15; high=3.32},
        @{id='hall-main-aisle'; x=-.4; z=62.2; low=3.15; high=3.32; capture=$true},
        @{id='hall-screen-approach'; x=3.8; z=64.8; low=3.15; high=3.32},
        @{id='hall-service-room'; x=10.2; z=65.0; low=3.15; high=3.32; capture=$true},
        @{id='hall-east-yard'; x=15.0; z=65.0},
        @{id='armoury-cross-lane'; x=15.0; z=58.0},
        @{id='armoury-west-entry'; x=22.0; z=58.0; low=3.12; high=3.28},
        @{id='armoury-racks'; x=26.0; z=58.0; low=3.12; high=3.28; capture=$true},
        @{id='armoury-south-yard'; x=26.0; z=50.3; capture=$true}
    ) } elseif ($wing -eq 'court-stairs') { @(
        # Both fixed court flights -- distinct from the Highridge perimeter
        # stairs and the attack ladders. Approach behind the reserve rows.
        @{id='stairs-reserve-shoulder'; x=-7.45; z=12.0},
        @{id='stairs-west-side'; x=-9.5; z=17.1; low=2.25; high=2.56; capture=$true},
        @{id='stairs-court-shoulder'; x=-9.5; z=24.2; low=2.25; high=2.56},
        @{id='stairs-west-foot'; x=-13.60; z=24.20; low=2.25; high=2.56; capture=$true},
        @{id='stairs-west-lower'; x=-13.60; z=19.39; low=3.44; high=3.75},
        @{id='stairs-west-middle'; x=-13.60; z=15.95; low=4.62; high=4.96; capture=$true},
        @{id='stairs-west-upper'; x=-13.60; z=9.07; low=7.03; high=7.37},
        @{id='stairs-west-tread-top'; x=-13.60; z=5.63; low=8.26; high=8.54},
        @{id='stairs-west-wall-landing'; x=-13.60; z=3.95; low=8.26; high=8.54; capture=$true},
        # Descending feet can legitimately keep the higher support while
        # any of the capsule overlaps it. Stop past that edge, not right
        # when the feet center enters the next tread.
        @{id='stairs-west-return-upper'; x=-13.60; z=9.25; low=7.03; high=7.37},
        @{id='stairs-west-return-middle'; x=-13.60; z=16.13; low=4.62; high=4.96},
        @{id='stairs-west-return-lower'; x=-13.60; z=19.57; low=3.44; high=3.75},
        @{id='stairs-west-return-court'; x=-13.60; z=24.20; low=2.25; high=2.56},
        @{id='stairs-court-cross-west'; x=-5.0; z=24.20; low=2.25; high=2.56},
        @{id='stairs-court-cross-east'; x=3.5; z=24.20; low=2.25; high=2.56},
        @{id='stairs-east-approach'; x=10.2; z=24.20; low=2.25; high=2.56},
        @{id='stairs-east-foot'; x=13.60; z=24.20; low=2.25; high=2.56; capture=$true},
        @{id='stairs-east-lower'; x=13.60; z=19.39; low=3.44; high=3.75},
        @{id='stairs-east-middle'; x=13.60; z=15.95; low=4.62; high=4.96},
        @{id='stairs-east-upper'; x=13.60; z=9.07; low=7.03; high=7.37},
        @{id='stairs-east-tread-top'; x=13.60; z=5.63; low=8.26; high=8.54},
        @{id='stairs-east-wall-landing'; x=13.60; z=3.95; low=8.26; high=8.54; capture=$true}
    ) } elseif ($wing -eq 'front') { @(
        # Approach from the west side of the central lane. The actual ram
        # uses X=+1.6, and the west screen is X=-12.5, Z=-29.6. Do not step
        # through either object or through the gate in this exterior check.
        @{id='front-west-shoulder'; x=-8.1; z=-37.7},
        @{id='front-screen-shoulder'; x=-9.65; z=-31.9; capture=$true},
        @{id='front-below-wall'; x=-8.9; z=-22.4},
        @{id='front-south-apron'; x=-5.7; z=-14.0; capture=$true}
    ) } else { throw 'Unknown Highridge route wing.' }
    if ($BarracksOnly) {
        $ids=@('reserve-shoulder','behind-reserves','west-cross-midpoint','west-cross-lane','barracks-east-apron',
            'barracks-east-door','barracks-interior','barracks-south-sill','barracks-south-yard')
        $marks=@($marks | Where-Object { $_.id -in $ids })
        if($marks.Count -ne $ids.Count){throw 'Cannot resolve the original barracks approach.'}
        ($marks | Where-Object { $_.id -eq 'barracks-east-apron' }).capture=$true
    }
    [ordered]@{visit=$visit; session=$nativeSession; actor=$player.entity; status='walking'; wing=$wing; marks=$marks;
        segment=$(if($BarracksOnly){'barracks'}elseif($wing -eq 'rear'){'rear-three-buildings'}elseif($wing -eq 'front'){'south-approach'}elseif($wing -eq 'court-stairs'){'both-south-court-stairs'}else{'wall-and-room'});
        legs=[Collections.Generic.List[object]]::new(); captures=[Collections.Generic.List[object]]::new(); last=$null}
}

function New-HighridgeBreachWalk($exterior,$snap,$battle) {
    if ($exterior.status -ne 'native_route_complete' -or !$battle.westBreachOpen -or
        $exterior.visit -ne $battle.visitId -or $exterior.session -ne $snap.sessionId) {
        throw 'The completed exterior approach and the live verified west route must belong to the same visit.'
    }
    # IsekaiCastleMapLayout: west bay center x=-9.30, wall faces z=-2.85/+0.85.
    # Use the verified center lane, not the adjacent gate or the elevated wall.
    # Waypoint tolerance (0.32 m) leaves each exterior/interior mark wholly
    # on its own side of the actual curtain. The throat mark is inside it.
    $marks=@(
        @{id='breach-outside-staging'; x=-9.30; z=-5.1},
        @{id='breach-throat'; x=-9.30; z=-1.05; capture=$true},
        @{id='breach-inside-landing'; x=-9.30; z=3.4},
        @{id='breach-inner-court'; x=-9.30; z=7.8; capture=$true}
    )
    [ordered]@{visit=$exterior.visit; session=$exterior.session; actor=$exterior.actor; status='walking';
        wing='front'; segment='west-breach-to-inner-court'; marks=$marks;
        legs=[Collections.Generic.List[object]]::new(); captures=[Collections.Generic.List[object]]::new(); last=$null}
}

function Read-HighridgeGateRamImpact([string]$log, [long]$visit, $ram) {
    if (!$ram -or !$ram.id -or !$ram.generation -or $visit -le 0) { return $null }
    # Both the target's generation and the lethal stroke are part of the
    # native receipt. A lost-equipment toast is not a ram contact.
    $from='^\[CloudbreakRamImpact\] round='+$visit+' ram='+$ram.id+':'+$ram.generation
    $pattern=$from+' crew=[1-9]\d*:[1-9]\d* gate=(?<gate>[1-9]\d*):(?<generation>[1-9]\d*) stroke=(?<stroke>[1-9]\d*) damage=(?<damage>\d+(?:\.\d+)?) destroyed=1 z=-?\d+(?:\.\d+)?$'
    $hit=Select-String -LiteralPath $log -Pattern $pattern | Select-Object -Last 1
    if (!$hit) { return $null }
    $values=$hit.Matches[0].Groups
    $damage=[double]::Parse($values['damage'].Value,[Globalization.CultureInfo]::InvariantCulture)
    if ($damage -le 0) { return $null }
    [ordered]@{ram=$ram; gate=@{id=[int]$values['gate'].Value;generation=[int]$values['generation'].Value};
        stroke=[int]$values['stroke'].Value; damage=$damage; log=$hit.Line; line=$hit.LineNumber}
}

function New-HighridgeGateWalk($exterior,$snap,$battle) {
    $p=$snap.summary.player
    $at=$p.position
    if ($exterior.status -ne 'native_route_complete' -or !$battle.gateOpenVerified -or
        $exterior.visit -ne $battle.visitId -or $exterior.session -ne $snap.sessionId -or
        !$p.alive -or !$p.grounded -or $p.entity -ne $exterior.actor -or $at.Count -ne 3 -or
        [Math]::Abs($at[0]-8114.30) -gt .75 -or [Math]::Abs($at[2]+14.0) -gt .90) {
        throw 'No same-actor grounded west shoulder and real verified main gate in this visit.'
    }
    # Signed western lane from IsekaiCastleGateApproach, outside the ram.
    # The middle mark must be inside the real gate aperture and the nominal
    # south wall's front/back planes (-2.85/+0.85), not the west breach.
    $marks=@(
        @{id='gate-approach-merge'; x=-1.65; z=-7.15; low=2.25; high=2.56},
        @{id='gate-throat'; x=-1.65; z=-1.00; low=2.25; high=2.56; capture=$true},
        @{id='gate-court-exit'; x=-1.65; z=3.20; low=2.25; high=2.56},
        @{id='gate-inner-court'; x=-1.65; z=7.2; low=2.25; high=2.56; capture=$true}
    )
    [ordered]@{visit=$exterior.visit; session=$exterior.session; actor=$exterior.actor; status='walking';
        wing='front'; segment='verified-main-gate-to-inner-court'; marks=$marks;
        legs=[Collections.Generic.List[object]]::new(); captures=[Collections.Generic.List[object]]::new(); last=$null}
}

function Update-HighridgeWardWalk($walk,$snap,$battle,[scriptblock]$submit,[scriptblock]$capture) {
    $p=$snap.summary.player
    $at=$p.position
    $step=[long]$battle.physicsStep
    if ($walk.visit -ne $battle.visitId -or $walk.session -ne $snap.sessionId -or !$p.alive -or
        $p.entity -ne $walk.actor -or $at.Count -ne 3 -or $p.velocity.Count -ne 3) {
        throw 'Highridge walk player, lifetime or position changed.'
    }
    $walk.last=[ordered]@{step=$step; frame=$snap.frameId; feet=$at; grounded=$p.grounded}
    $i=$walk.legs.Count
    $leg=if($i){$walk.legs[$i-1]}else{$null}
    if ($leg -and !$leg.reached) {
        $mark=$walk.marks[$i-1]
        if ($step-$leg.step -gt 340) {
            $walk.status='checkpoint_not_reached'
            throw ('Highridge walk stopped at '+$mark.id+'; actual feet='+($at -join ',')+' goal='+($leg.goal -join ','))
        }
        $heightOk= !$mark.ContainsKey('low') -or ($at[1] -ge $mark.low -and $at[1] -le $mark.high)
        if (!$p.grounded -or !$heightOk -or [math]::Abs($at[0]-$leg.goal[0])-gt .32 -or
            [math]::Abs($at[2]-$leg.goal[1])-gt .32) { return }
        if ($mark.capture) {
            # The normal movement lease must have come to a real standstill
            # before saving player presentation, not a camera in transit.
            if (@($p.velocity | Where-Object {[math]::Abs($_)-gt .14}).Count) {return}
            $img=& $capture ('highridge-'+$mark.id)
            $walk.captures.Add(@{id=$mark.id; step=$step; frameBeforeCapture=$snap.frameId; feet=$at; capture=$img})
        }
        $leg.reached=$walk.last
        Write-Host ('Highridge grounded: '+$mark.id+' at step '+$step)
    }
    if ($i -ge $walk.marks.Count) { $walk.status='native_route_complete'; return }
    if (!$p.grounded) { return }
    $next=$walk.marks[$i]
    $goal=@((8120.0+$next.x),[double]$next.z)
    $request=& $submit @{cmd='move_player_to_point'; targetXZ=$goal; durationSeconds=5.0; stopDistance=.19;
        sprint=$false; aiIntent=('Highridge ordinary walk: '+$next.id)}
    $walk.legs.Add([ordered]@{id=$next.id; step=$step; frame=$snap.frameId; goal=$goal; request=$request; reached=$null})
}

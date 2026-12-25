// Read-only clock/coverage review. Does not score the look of the rendered
// video or treat H.264's constant-rate samples as distinct native game frames.
import { readFileSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { createHash } from 'node:crypto';
import assert from 'node:assert/strict';

function inspectPairView(list, requested, hit, round, nativeHistory = [], expectedOpening = null) {
  const rendered = (r, owner) => r.kind === 'native_camera' && r.renderView?.owner === owner &&
    r.renderView.frame === r.frame && r.renderView.round === round &&
    r.renderView.eye?.length === 3 && r.renderView.eye.every(Number.isFinite);
  const shots = [...list, ...nativeHistory]
    .filter((r) => r.frame > requested.frame && r.frame <= hit.frame && rendered(r, 'pair'))
    .sort((a,b) => a.frame-b.frame);
  const establish = shots.find((r) => r.shot?.shot === 'establish' && r.shot.openingSerial > 0 &&
    (expectedOpening === null || r.shot.openingSerial === expectedOpening));
  const together = establish && shots.find((r) => r.frame > establish.frame && r.shot?.shot === 'together' &&
    r.shot.openingSerial === establish.shot.openingSerial);
  const rest = together && list.find((r) => r.frame > hit.frame && rendered(r, 'ordinary_follow'));
  const impact = together && rest && [...list,...nativeHistory].find((r) => r.frame > together.frame && r.frame < rest.frame &&
    rendered(r, 'pair') && r.shot?.shot === 'impact' && r.shot.openingSerial === together.shot.openingSerial);
  return { together, rest, impact };
}

function ownsNativeRound(o, round) {
  const arena=o.arenaSession, encounter=o.fieldEncounter;
  const same=(actual, expected)=>actual?.id===expected.id && actual?.generation===expected.generation;
  return o.type==='observation' && arena?.active && arena.owned && arena.sessionId===round.round &&
    o.player?.entity===round.actor && arena.playerGeneration===round.actorGeneration &&
    encounter?.active && encounter.enemies?.length===1 && same(encounter.enemies[0],round.boss) &&
    same(encounter.companion,round.companion);
}

function hasFocusedArm(armFrame, links, records) {
  return Number.isSafeInteger(armFrame) && links.some(o => o.frame === armFrame && o.view.companionTier === 1 &&
    o.view.companionPhase === 5 && o.view.pairCompanionHit && o.view.companionShot > 0) &&
    records.some(o => o.kind === 'call' && o.tier === 1 && o.frame < armFrame);
}

function hasLiveMajorOffer(links, frame) {
  return Number.isSafeInteger(frame) && links.some(o => o.frame === frame && o.view.companionTier === 2 &&
    o.view.companionPhase === 1 && o.view.mayCall === true);
}

function hasLateJointArm(video, links, readyFrame, boss) {
  if (!Number.isSafeInteger(video.armFrame) || !(video.readyTriggerFrame > video.armFrame) ||
      !Number.isSafeInteger(readyFrame) || readyFrame < video.readyTriggerFrame) return false;
  if (video.readyTriggerKind == null || video.readyTriggerKind === 'eligible_offer')
    return hasLiveMajorOffer(links,video.readyTriggerFrame);
  return video.readyTriggerKind === 'chain_ready' && links.some(({frame,view})=>frame===video.readyTriggerFrame &&
    view.pressureTarget===boss.id && view.pressureGeneration===boss.generation &&
    Number.isSafeInteger(view.pressureRequired) && view.pressureRequired>1 &&
    view.pressureContacts===view.pressureRequired-1 && Number.isFinite(view.pressureSeconds) && view.pressureSeconds>0);
}

function observeRangedDistance(rows, firstFrame, hitFrame) {
  const position = p => Array.isArray(p) && p.length === 3 && p.every(Number.isFinite);
  const samples = [];
  for (const o of rows) {
    if (o.frame < firstFrame || o.frame > hitFrame || o.arenaSession.renderView?.frame !== o.frame) continue;
    const p=o.player.position, n=o.fieldEncounter.companion.position, b=o.fieldEncounter.enemies[0].position;
    if (![p,n,b].every(position)) continue;
    const u=[p[0]-b[0],p[2]-b[2]], v=[n[0]-b[0],n[2]-b[2]];
    samples.push({frame:o.frame, heroM:Math.hypot(...u), niaM:Math.hypot(...v),
      duoM:Math.hypot(p[0]-n[0],p[2]-n[2]),
      angleAtTargetDeg:Math.atan2(Math.abs(u[0]*v[1]-u[1]*v[0]),u[0]*v[0]+u[1]*v[1])*180/Math.PI});
  }
  samples.sort((a,b)=>a.frame-b.frame);
  const first=samples[0], last=samples.at(-1);
  if (samples.length < 2 || first.frame !== firstFrame || last.frame !== hitFrame)
    return {status:'native_distance_frames_missing',samples:samples.length};
  const minHero=Math.min(...samples.map(s=>s.heroM));
  return {status:first.heroM>=4.8 && first.heroM<=7.3 && first.niaM<=10 && minHero>=3.6 ?
    'observed_midrange' : 'observed_distance_collapsed', samples:samples.length, first, last, minHero,
    maxFrameGap:Math.max(...samples.slice(1).map((s,i)=>s.frame-samples[i].frame))};
}

function observePrepositionedBowOffer(rows, round, request) {
  const frame=request.offerFrame;
  if (!Number.isSafeInteger(frame) || frame>request.frame) return null;
  const offered=rows.find(o=>o.frame===frame);
  const freshCall=rows.find(o=>o.frame===request.frame);
  const nativeOffer=o=>o?.arenaSession.weaponReplay?.companionTier===2 && o.arenaSession.weaponReplay.companionPhase===1;
  if (!nativeOffer(offered) || !nativeOffer(freshCall) || freshCall.arenaSession.weaponReplay.mayCall!==true ||
      round.inputs.some(i=>i.action==='approach' && i.frame>frame && i.frame<=request.frame)) return null;
  const hero=offered.player.position, enemy=offered.fieldEncounter.enemies[0].position;
  if (!hero || !enemy) return null;
  const distance=Math.hypot(hero[0]-enemy[0],hero[2]-enemy[2]);
  if (!(distance>=4.8 && distance<=7.3)) return null;
  return {frame,distance,callFrame:request.frame,foeActionAtCall:freshCall.fieldEncounter.enemies[0].action,
    foeActionSerialAtCall:freshCall.fieldEncounter.enemies[0].serial,
    foePhaseAtCall:freshCall.fieldEncounter.enemies[0].actionPhase};
}

const rangedWeapons = {
  Bow: {action:'PlayerShoot', id:'14', kind:'0', socket:'bone'},
  Conductor: {action:'StaffBolt', id:'23', kind:'1', socket:'conductor_crystal'},
};
const positiveId = (n) => Number.isSafeInteger(n) && n > 0;
const readLines = (dir, file) => readFileSync(join(dir, file), 'utf8').trim().split(/\r?\n/);
const fields = (line) => Object.fromEntries([...line.matchAll(/(?:^|\s)([A-Za-z0-9_]+)=([^\s]+)/g)].map((m) => [m[1],m[2]]));
const coverageDigest = (dir, file) => createHash('sha256').update(readFileSync(join(dir, file))).digest('hex').toUpperCase();

function verifyGroupFrameSubmissions(frames, round, pairView, details = [], targetShots = []) {
  if (!frames.length) return null; // earlier builds did not expose pose-envelope measurements
  const opening=pairView.together.shot.openingSerial;
  const belongs = f => Number(f.round)===round && Number(f.opening)===opening;
  const related = frames.filter(belongs);
  const fits = f => f && f.fit==='1' && f.rigMask==='3' && Number(f.points)>=23 &&
    ['left','right','low','high','dollyM'].every(key=>Number.isFinite(Number(f[key]))) && Number(f.dollyM)<=.01501;
  const together=related.find(f=>Number(f.frame)===pairView.together.frame && (f.stage==='together'||f.stage==='retained'));
  const impact=pairView.impact && related.find(f=>Number(f.frame)===pairView.impact.frame && f.stage==='impact');
  const detailImpact=pairView.impact && (details.some(f=>validDetailFrame(f,round,opening,pairView.impact.frame,'impact')) ||
    targetShots.some(f=>validTargetShot(f,round,opening,pairView.impact.frame)));
  if (!fits(together) || (pairView.impact && !fits(impact) && !detailImpact) || related.some(f=>!fits(f)))
    throw Error('joint pose-envelope bounds lack a same-frame camera join or leave the framing region');
  return {meaning:'camera reprojects previous submitted lead and companion rigs plus live body bounds; not a pixel or human approval',
    opening, joined:related.length, togetherFrame:Number(together.frame), impactFrame:impact?Number(impact.frame):null,
    farLeft:Math.min(...related.map(f=>Number(f.left))), farRight:Math.max(...related.map(f=>Number(f.right))),
    lowest:Math.min(...related.map(f=>Number(f.low))), highest:Math.max(...related.map(f=>Number(f.high)))};
}

function validDetailFrame(f, round, opening, frame, stage) {
  return f.round===String(round) && f.opening===String(opening) && Number(f.frame)===frame &&
    f.stage===stage && f.fit==='1' && Number(f.points)===6 &&
    ['-1','1'].includes(f.side) && Number.isSafeInteger(Number(f.lens)) && Number(f.lens)>=0 &&
    Number.isFinite(Number(f.handGap)) && Number.isFinite(Number(f.range)) && Number(f.range)>0;
}

function validTargetShot(f, round, opening, frame) {
  return Number(f.round)===round && Number(f.opening)===opening && Number(f.frame)===frame &&
    ['-1','1'].includes(f.side) && Number.isSafeInteger(Number(f.lens)) && Number(f.lens)>=0 &&
    Number.isFinite(Number(f.shotGap)) && Number(f.shotGap)>=0 && Number(f.projectile)>0;
}

function verifyBlackStage(detail, target, switches, natives, pairView, hit, round, projectile, requireFront = false) {
  const opening=pairView.together.shot.openingSerial;
  const focus=switches.filter(f=>Number(f.round)===round && Number(f.opening)===opening);
  const enter=focus.filter(f=>f.active==='1'), leave=focus.filter(f=>f.active==='0');
  const draw=natives.find(r=>r.frame>pairView.together.frame && r.frame<hit.frame && r.renderView.owner==='pair' &&
    r.shot?.shot==='draw' && r.shot.blackStage===true && detail.some(f=>validDetailFrame(f,round,opening,r.frame,'draw')));
  const impact=pairView.impact;
  const receiver=impact && target.find(f=>validTargetShot(f,round,opening,impact.frame) && Number(f.projectile)===projectile);
  const drawSide=draw && detail.find(f=>validDetailFrame(f,round,opening,draw.frame,'draw'))?.side;
  const moved=(a,b)=>Math.hypot(...a.renderView.eye.map((x,i)=>x-b.renderView.eye[i]));
  if (enter.length!==1 || leave.length!==1 || Number(enter[0].frame)>pairView.together.frame ||
      pairView.together.shot.blackStage!==true || !draw || !receiver || impact.shot.blackStage!==true ||
      receiver.side!==drawSide || !(draw.frame<impact.frame && impact.frame<Number(leave[0].frame) &&
      Number(leave[0].frame)<=pairView.rest.frame) || pairView.rest.shot?.blackStage===true ||
      moved(draw,pairView.together)<=.35 || moved(impact,draw)<=.35)
    throw Error('black-box take lacks distinct staged lead, bow, native receiver portrait, or ordinary return');
  if (requireFront && (enter[0].shot!=='establish' || !(Number(receiver.faceCos)>=.12)))
    throw Error('black-box did not begin on the authored ready beat or show the receiver from its front quarter');
  return {opening, stageEnterFrame:Number(enter[0].frame), leadFrame:pairView.together.frame, drawFrame:draw.frame,
    receiverFrame:impact.frame, receiverProjectile:projectile, receiverCameraTravelM:moved(impact,draw),
    receiverFaceCos:receiver.faceCos==null?null:Number(receiver.faceCos),
    stageEnterBeat:enter[0].shot??null, stageExitFrame:Number(leave[0].frame), ordinaryFrame:pairView.rest.frame,
    meaning:'render ownership and scene visibility only; review the actual video for silhouettes and impact'};
}

function verifyAuthoredCut(detailRows, native, pairView, hit, round) {
  const opening=pairView.together.shot.openingSerial, owner='pair';
  const take=(stage,frame) => detailRows.find(f=>validDetailFrame(f,round,opening,frame,stage));
  const draw=native.find(r=>r.frame>pairView.together.frame && r.frame<hit.frame &&
    r.renderView.owner===owner && r.shot?.openingSerial===opening && r.shot?.shot==='draw' && take('draw',r.frame));
  const impact=pairView.impact && take('impact',pairView.impact.frame);
  if (!draw || !impact) throw Error('authored draw insert or its selected impact frame was not actually rendered');
  const bow=take('draw',draw.frame);
  const span=Math.hypot(...draw.renderView.eye.map((n,i)=>n-pairView.together.renderView.eye[i]));
  if (!(span>.35) || impact.side!==bow.side || impact.lens!==bow.lens)
    throw Error('the insert did not cut to a distinct camera or retain its same-side shot through impact');
  return {drawFrame:draw.frame,impactFrame:pairView.impact.frame,side:Number(bow.side),
    lens:Number(bow.lens),eyeTravelM:span,meaning:'distinct rendered shots and live hand proxies; not an artistic approval'};
}

function verifyFocusedSwordContacts(round, opening, hit, lines, rows) {
  const players = {player:`${round.actor}:${round.actorGeneration}`,
    nia:`${round.companion.id}:${round.companion.generation}`, target:`${round.boss.id}:${round.boss.generation}`};
  const native = lines.filter(line=>line.startsWith('[NiaFollowup] ')).map(fields).filter(f=>
    f.round===String(round.round) && f.openingSerial===String(opening) && f.tier==='combo' &&
    Object.entries(players).every(([key,value])=>f[key]===value));
  const called=native.findIndex(f=>f.stage==='called'), steelIndex=native.findIndex(f=>f.stage==='player_hit');
  const arrowIndex=native.findIndex(f=>f.stage==='combo_hit');
  const steel=native[steelIndex], arrow=native[arrowIndex];
  if (!(called>=0 && steelIndex>called && arrowIndex>steelIndex && Number(steel.playerSerial)===hit.view.pairPlayerSerial &&
      Number(arrow.projectile)===hit.view.companionShot && arrow.playerSerial===steel.playerSerial &&
      Number(arrow.serial)>0 && arrow.playerHit==='1' && arrow.niaHit==='1')) throw Error('missing native sword pair registration');
  const hpMatches=(number,logged)=>Number.isFinite(number) && Math.abs(number-Number(logged))<=.011;
  const actual = (f,actor,generation,serial,projectile,action) => round.nativeEvents.filter(e=>
    e.type==='CombatDamage' && e.sequence>round.startSequence && e.actor===actor && e.actorGeneration===generation &&
    e.target===round.boss.id && e.targetGeneration===round.boss.generation && e.combatAction===action &&
    e.hasContact===true && e.hasHealthDelta===true && e.actionSerial===Number(serial) && e.projectileSerial===projectile &&
    e.healthBefore>e.healthAfter && hpMatches(e.healthBefore,f.hpBefore) && hpMatches(e.healthAfter,f.hpAfter) &&
    rows.some(o=>o.recentGameplayEvents?.some(d=>d.sequence===e.sequence && d.actor===actor && d.actorGeneration===generation &&
      d.target===e.target && d.targetGeneration===e.targetGeneration && d.actionSerial===e.actionSerial && d.projectileSerial===projectile &&
      d.type===e.type && d.healthBefore===e.healthBefore && d.healthAfter===e.healthAfter && d.hasContact===true && d.hasHealthDelta===true)));
  const player=actual(steel,round.actor,round.actorGeneration,steel.playerSerial,0,'Light1');
  const partner=actual(arrow,round.companion.id,round.companion.generation,arrow.serial,Number(arrow.projectile),'EnemyShoot');
  if (player.length!==1 || partner.length!==1 || player[0].sequence>=partner[0].sequence)
    throw Error('registered sword pair lacks two independently correlated native damage events');
  return {opening, playerDamageSequence:player[0].sequence, companionDamageSequence:partner[0].sequence,
    playerActionSerial:Number(steel.playerSerial), companionProjectile:Number(arrow.projectile)};
}

function readSwordDirector(rows, round, opening) {
  const same = rows.filter(f=>f.round===String(round) && f.openingSerial===String(opening) && f.tier==='combo');
  const entry = same.findIndex(f=>f.stage==='performance_start');
  const steel = same.findIndex(f=>f.stage==='player_hit');
  const arrow = same.findIndex(f=>f.stage==='combo_hit');
  const returned = same.findIndex(f=>f.stage==='performance_return');
  const hasRefusal = same.some(f=>f.stage==='performance_declined' || f.stage==='performance_aborted');
  if (!(entry>=0 && steel>entry && arrow>steel && returned>arrow && !hasRefusal &&
    same[arrow].playerSerial===same[steel].playerSerial &&
    Number(same[steel].swordOrBowAt)>0 && Number(same[arrow].niaAt)>Number(same[steel].swordOrBowAt))) return null;
  return {opening, swordContactSeconds:Number(same[steel].swordOrBowAt),
    arrowContactSeconds:Number(same[arrow].niaAt), exit:'native_performance_return'};
}

function verifyRangedNative(report, inspection, round, lines, nativeRows) {
  const weapon = rangedWeapons[report.enduranceWeapon];
  const proof = round.rangedProof;
  const pair = proof?.pair;
  if (!weapon || !pair || report.entry !== 'GreenfallCombatArena/adventurer_boss' || !report.enduranceRequested ||
      round.bossMaxHpAtEntry !== 7800 || !inspection.normalPresentation || !inspection.fieldJourney ||
      !inspection.arenaBossTrial || !inspection.arenaEnduranceTrial || !inspection.approvedAdventurerSkinTrial ||
      inspection.scope !== 'authored_game_combat_diagnostic_no_save' || inspection.scene !== 'overworld' ||
      inspection.arenaEnduranceWeapon !== report.enduranceWeapon || inspection.sha256 !== report.executableSha256 ||
      !/^[a-f0-9]{64}$/i.test(inspection.sha256) || inspection.pid !== report.pid || !positiveId(report.pid) ||
      !positiveId(round.round) || !positiveId(pair.opening) || proof.status !== report.status ||
      !['native_ranged_input_and_pair_matched','native_pair_matched_ordinary_input_unproved'].includes(proof.status)) {
    throw Error('ranged native proof is not bound to this ordinary endurance arena and exact Release');
  }
  const hero = `${round.actor}:${round.actorGeneration}`, nia = `${round.companion.id}:${round.companion.generation}`;
  const target = `${round.boss.id}:${round.boss.generation}`;
  const inRound = lines.map((line, index) => ({line,index,value:fields(line)}));
  const start = inRound.filter(({line,value}) => line.startsWith('[ArenaRound] started ') && value.session === String(round.round));
  const end = inRound.filter(({line,value}) => line.startsWith('[ArenaRound] stopped ') && value.session === String(round.round));
  const terminal = round.terminal;
  if (start.length !== 1 || end.length !== 1 || start[0].index >= end[0].index || start[0].value.player !== hero ||
      end[0].value.outcome !== 'withdrawal' || end[0].value.hierarchyResidual !== '0' || end[0].value.projectileResidual !== '0' ||
      !terminal?.inputRequested || terminal.nativeReason !== 'withdrawal' ||
      ['ownedRoots','ownedProjectiles','hierarchyResidual','projectileResidual'].some((k) => terminal[k] !== 0)) {
    throw Error('ranged round lacks the same owned start and ordinary withdrawal/zero-residue evidence');
  }
  const exact = (key, tag) => {
    const row = inRound.filter(({line,index}) => index > start[0].index && index < end[0].index &&
      line.startsWith(`[${tag}] `) && line === pair[key]);
    if (row.length !== 1) throw Error(`missing or ambiguous native ${key} in the owned ranged round`);
    return row[0];
  };
  const followup = (key, stage) => {
    const row = exact(key, 'NiaFollowup'), f = row.value;
    if (f.stage !== stage || f.tier !== 'combo' || f.round !== String(round.round) || f.openingSerial !== String(pair.opening) ||
        f.player !== hero || f.nia !== nia || f.target !== target) throw Error(`ranged ${key} scope or owner mismatch`);
    return row;
  };
  const call = followup('call','called'), playerReg = followup('playerRegistration','player_released');
  const niaReg = followup('niaRegistration','released'), hit = followup('terminal','combo_hit');
  const playerLaunch = exact('playerLaunch','CombatProjectileRelease'), niaLaunch = exact('niaLaunch','CombatProjectileRelease');
  const f = hit.value, pSerial = Number(f.playerSerial), nSerial = Number(f.serial);
  const pShot=Number(f.playerProjectile), nShot=Number(f.projectile);
  const emitted = (e, actor, serial, id, kind, socket) => e.value.actor === actor && e.value.serial === serial &&
    e.value.action === id && e.value.kind === kind && e.value.socket === socket && e.value.emitted === '1';
  if (![pSerial,nSerial,pShot,nShot].every(positiveId) || pShot === nShot || f.playerHit !== '1' || f.niaHit !== '1' ||
      playerReg.value.playerSerial !== f.playerSerial || playerReg.value.playerProjectile !== f.playerProjectile ||
      niaReg.value.serial !== f.serial || niaReg.value.projectile !== f.projectile ||
      !(call.index < playerReg.index && playerReg.index < playerLaunch.index && playerLaunch.index < hit.index &&
        call.index < niaLaunch.index && niaLaunch.index < niaReg.index && niaReg.index < hit.index) ||
      !emitted(playerLaunch,hero,f.playerSerial,weapon.id,weapon.kind,weapon.socket) ||
      !emitted(niaLaunch,nia,f.serial,'11','0','bone')) {
    throw Error('ranged terminal does not bind both distinct registered and emitted projectiles');
  }
  const sameDamage = (e,d) => ['sequence','type','actor','actorGeneration','target','targetGeneration','projectileSerial',
    'combatAction','actionSerial','hasHealthDelta','healthBefore','healthAfter','hasContact'].every((key) => e[key] === d[key]);
  const actualDamage = (d, actor, gen, attack, serial, projectile) => d?.type === 'CombatDamage' && positiveId(d.sequence) &&
    d.sequence > round.startSequence && d.actor === actor && d.actorGeneration === gen && d.target === round.boss.id &&
    d.targetGeneration === round.boss.generation && d.combatAction === attack && d.actionSerial === serial &&
    d.projectileSerial === projectile && d.hasContact === true && d.hasHealthDelta === true && Number.isFinite(d.healthBefore) &&
    Number.isFinite(d.healthAfter) && d.healthBefore > d.healthAfter &&
    round.nativeEvents.some((e) => sameDamage(e,d)) &&
    nativeRows.some((o) => o.recentGameplayEvents?.some((e) => sameDamage(e,d)));
  if (!actualDamage(pair.playerDamage,round.actor,round.actorGeneration,weapon.action,pSerial,pShot) ||
      !actualDamage(pair.niaDamage,round.companion.id,round.companion.generation,'EnemyShoot',nSerial,nShot) ||
      pair.playerDamage.sequence === pair.niaDamage.sequence) throw Error('same-owner native positive damage for both ranged projectiles not found');
  return {status:'native_ranged_pair_correlated', weapon:report.enduranceWeapon, round:round.round, opening:pair.opening,
    player:hero, nia, target, playerActionSerial:pSerial, companionActionSerial:nSerial, playerProjectile:pShot, companionProjectile:nShot,
    playerDamageSequence:pair.playerDamage.sequence, companionDamageSequence:pair.niaDamage.sequence};
}

if (process.argv[2] === '--self-check') {
  // Static JSON acceptance examples; no game simulation or visual proof.
  const camera = (frame, owner, shot, serial = 7, round = 42) => ({kind:'native_camera', frame,
    shot:shot ? {shot, openingSerial:serial} : null, renderView:{owner, frame, round, eye:[1,2,3]}});
  const requested = {frame:100}, hit = {frame:104};
  const directorRows = ['performance_start','player_hit','combo_hit','performance_return']
    .map(stage => ({stage,round:'42',openingSerial:'7',tier:'combo',playerSerial:'19',swordOrBowAt:'.49',niaAt:'.66'}));
  assert.equal(readSwordDirector(directorRows,42,7)?.arrowContactSeconds,.66);
  assert.equal(readSwordDirector(directorRows.slice(1),42,7),null);
  assert.equal(readSwordDirector(directorRows,42,8),null);
  assert.equal(readSwordDirector([...directorRows,{...directorRows[0],stage:'performance_aborted'}],42,7),null);
  const tightTake = camera(104,'pair','draw');
  tightTake.renderView.eye=[1.8,2,3];
  const tightImpact = camera(108,'pair','impact');
  const detail = (stage,frame) => ({stage,frame:String(frame),round:'42',openingSerial:'7',
    opening:'7',lens:'0',side:'1',fit:'1',points:'6',handGap:'.08',range:'2.70'});
  const actualCut = {together:camera(103,'pair','together'),impact:tightImpact};
  const inserts = [detail('draw',104), detail('impact',108)];
  assert.equal(verifyAuthoredCut(inserts,[tightTake],actualCut,{frame:107},42).drawFrame,104);
  assert.throws(()=>verifyAuthoredCut(inserts,[camera(104,'pair','draw')],actualCut,{frame:107},42));
  assert.throws(()=>verifyAuthoredCut([inserts[0],{...inserts[1],side:'-1'}],[tightTake],actualCut,{frame:107},42));
  const setup = camera(101, 'pair', 'establish'), together = camera(103, 'pair', 'together');
  const untilHit = [setup, together];
  const restored = camera(110, 'ordinary_follow');
  const stage=(row,eye)=>({...row,shot:{...row.shot,blackStage:true},renderView:{...row.renderView,eye}});
  const stagedLead=stage(together,[0,1,0]), stagedDraw=stage(tightTake,[1,1,0]),
    stagedReceiver=stage(tightImpact,[2,1,0]);
  const stagedView={together:stagedLead,impact:stagedReceiver,rest:restored};
  const receiver={round:'42',opening:'7',frame:'108',side:'1',lens:'0',shotGap:'.1',projectile:'22'};
  const switches=[{round:'42',opening:'7',frame:'102',active:'1'},{round:'42',opening:'7',frame:'109',active:'0'}];
  const stageReview=(t,s,v=stagedView)=>verifyBlackStage(inserts,t,s,[stagedDraw],v,{frame:107},42,22);
  assert.equal(stageReview([receiver],switches).receiverFrame,108);
  assert.throws(()=>stageReview([{...receiver,projectile:'23'}],switches));
  assert.throws(()=>stageReview([{...receiver,side:'-1'}],switches));
  assert.throws(()=>stageReview([receiver],switches.slice(0,1)));
  assert.throws(()=>stageReview([receiver],switches,{...stagedView,impact:stage(tightImpact,[1,1,0])}));
  const frontSwitches=[{...switches[0],shot:'establish'},switches[1]];
  assert.equal(verifyBlackStage(inserts,[{...receiver,faceCos:'.30'}],frontSwitches,[stagedDraw],stagedView,
    {frame:107},42,22,true).receiverFaceCos,.3);
  assert.throws(()=>verifyBlackStage(inserts,[{...receiver,faceCos:'-.30'}],frontSwitches,[stagedDraw],stagedView,
    {frame:107},42,22,true));
  const inspect = (list) => inspectPairView(list, requested, hit, 42);
  assert.equal(inspect([...untilHit, restored]).rest, restored);
  assert.equal(inspectPairView([...untilHit,restored], requested,hit,42,[],8).rest, undefined);
  assert.equal(inspectPairView([...untilHit,restored], requested,hit,42,[],7).rest, restored);
  assert.equal(inspect([...untilHit, {kind:'native_camera', frame:110, shot:null}]).rest, undefined);
  assert.equal(inspect([...untilHit, camera(110, 'other')]).rest, undefined);
  assert.equal(inspect([...untilHit, camera(110, 'ordinary_follow', null, 7, 41)]).rest, undefined);
  assert.equal(inspect([...untilHit, camera(103, 'ordinary_follow')]).rest, undefined);
  assert.equal(inspect([setup, camera(103, 'pair', 'together', 8), restored]).together, undefined);
  assert.equal(inspect([camera(101, 'other', 'establish'), together, restored]).together, undefined);
  assert.equal(inspect([...untilHit, {...restored, renderView:{...restored.renderView, frame:105}}]).rest, undefined);
  assert.equal(inspectPairView([setup, restored], requested, hit, 42, [together]).rest, restored);
  const round={round:42,actor:1,actorGeneration:2,boss:{id:3,generation:4},companion:{id:5,generation:6}};
  const own={type:'observation',arenaSession:{active:true,owned:true,sessionId:42,playerGeneration:2},player:{entity:1},
    fieldEncounter:{active:true,enemies:[round.boss],companion:round.companion}};
  assert.equal(ownsNativeRound(own,round),true);
  assert.equal(ownsNativeRound({...own,fieldEncounter:{...own.fieldEncounter,companion:{id:5,generation:9}}},round),false);
  const restoredInSameDriverPollAsHit=camera(104,'ordinary_follow');
  assert.equal(inspectPairView([setup,together,restoredInSameDriverPollAsHit],requested,hit,42).rest,undefined);
  assert.equal(inspectPairView([setup,together,restoredInSameDriverPollAsHit],requested,{frame:103},42).rest,restoredInSameDriverPollAsHit);
  const arm = {frame:97,view:{companionTier:1, companionPhase:5, pairCompanionHit:true, companionShot:11}};
  const smallCall = {kind:'call',tier:1,frame:90};
  assert.equal(hasFocusedArm(97,[arm],[smallCall]),true);
  assert.equal(hasFocusedArm(98,[arm],[smallCall]),false);
  assert.equal(hasFocusedArm(97,[arm],[{...smallCall,frame:97}]),false);
  assert.equal(hasFocusedArm(97,[{...arm, view:{...arm.view,companionShot:0}}],[smallCall]),false);
  assert.equal(hasFocusedArm(97,[arm],[{...smallCall,tier:2}]),false);
  const major = {frame:100,view:{companionTier:2, companionPhase:1, mayCall:true}};
  assert.equal(hasLateJointArm({armFrame:97,readyTriggerFrame:100},[major],101),true);
  assert.equal(hasLateJointArm({armFrame:97,readyTriggerFrame:100},[major],99),false);
  assert.equal(hasLateJointArm({armFrame:100,readyTriggerFrame:100},[major],101),false);
  const chain = {frame:100,view:{pressureTarget:3,pressureGeneration:4,pressureContacts:2,pressureRequired:3,pressureSeconds:3.9}};
  const chainVideo = {armFrame:97,readyTriggerFrame:100,readyTriggerKind:'chain_ready'};
  assert.equal(hasLateJointArm(chainVideo,[chain],101, round.boss),true);
  for (const wrong of [{pressureGeneration:5},{pressureContacts:1},{pressureSeconds:0}])
    assert.equal(hasLateJointArm(chainVideo,[{...chain,view:{...chain.view,...wrong}}],101,round.boss),false);
  for (const wrong of [{companionTier:1},{companionPhase:2},{mayCall:false}])
    assert.equal(hasLiveMajorOffer([{...major,view:{...major.view,...wrong}}],100),false);
  const distanceRow = (frame,position) => ({...own,frame,player:{entity:1,position},
    arenaSession:{renderView:{frame}},fieldEncounter:{enemies:[{position:[0,0,0]}],companion:{position:[0,0,5]}}});
  const callRow=distanceRow(101,[5,0,0]);
  assert.equal(observeRangedDistance([callRow,distanceRow(105,[4,0,0])],101,105).status,'observed_midrange');
  assert.equal(observeRangedDistance([callRow,distanceRow(105,[2,0,0])],101,105).status,'observed_distance_collapsed');
  assert.equal(observeRangedDistance([callRow],101,105).status,'native_distance_frames_missing');
  const openRow = (frame, position) => {
    const row=distanceRow(frame,position);
    row.arenaSession.weaponReplay={companionTier:2,companionPhase:1,mayCall:true};
    return row;
  };
  const prepos={offerFrame:101,frame:103};
  const validOffer=[openRow(101,[5.2,0,0]),openRow(103,[5.1,0,0])];
  assert.equal(observePrepositionedBowOffer(validOffer,{inputs:[]},prepos).frame,101);
  assert.equal(observePrepositionedBowOffer([openRow(101,[4.2,0,0]),validOffer[1]],{inputs:[]},prepos),null);
  assert.equal(observePrepositionedBowOffer(validOffer,{inputs:[{action:'approach',frame:102}]},prepos),null);
  const groupTrace={round:'42',opening:'7',frame:'103',stage:'together',fit:'1',rigMask:'3',points:'55',
    left:'-.89',right:'.65',low:'-.83',high:'.48',dollyM:'0'};
  const viewForGroup={together:{frame:103,shot:{openingSerial:7}}};
  assert.equal(verifyGroupFrameSubmissions([groupTrace],42,viewForGroup).joined,1);
  for (const wrong of [{frame:'104'},{rigMask:'1'},{fit:'0'},{dollyM:'.02'}])
    assert.throws(()=>verifyGroupFrameSubmissions([{...groupTrace,...wrong}],42,viewForGroup));
  console.log('Arena camera/identity receipt checks passed (static JSON fixtures; not runtime evidence).');
  process.exit(0);
}

const dir = process.argv[2];
const requireQueuedDodge = process.argv.includes('--require-queued-dodge');
const requireFrontPortrait = process.argv.includes('--require-front-portrait');
const requireBlackStage = requireFrontPortrait || process.argv.includes('--require-black-box');
const requireSwordDirector = requireBlackStage || requireQueuedDodge || process.argv.includes('--require-sword-director');
const requireStoryboard = process.argv.includes('--require-storyboard');
const json = (name) => JSON.parse(readFileSync(join(dir, name), 'utf8').replace(/^\uFEFF/, ''));
const verdict = {status: 'incomplete', meaning: 'source timestamps only, not audiovisual approval', cases: []};
try {
  const report = json('adventurer-boss-auto.json');
  const round = report.rounds[0];
  const rangedMode = Object.hasOwn(rangedWeapons, report.enduranceWeapon);
  const rangedJoint = round.video?.captureTier === 'ranged_joint';
  const lateJoint = round.video?.captureTier === 'joint' && round.video.readyTriggerFrame != null;
  const nativePath = join(dir, 'bridge', 'observe.jsonl');
  const nativeRows = existsSync(nativePath) ? readLines(dir,'bridge/observe.jsonl')
    .map((line) => JSON.parse(line)).filter(o=>ownsNativeRound(o,round)) : [];
  const groupFrames=readLines(dir,'stdout.log').filter(l=>l.startsWith('[NiaPairGroupFrame] ')).map(fields);
  const detailFrames=readLines(dir,'stdout.log').filter(l=>l.startsWith('[NiaPairDetailFrame] ')).map(fields);
  const targetShots=readLines(dir,'stdout.log').filter(l=>l.startsWith('[NiaPairTargetShot] ')).map(fields);
  const stageSwitches=requireBlackStage ? readLines(dir,'stdout.log').filter(l=>l.startsWith('[NiaPairStage] ')).map(fields) : [];
  const directorRows = requireSwordDirector ? readLines(dir,'stdout.log').filter(l=>l.startsWith('[NiaFollowup] ')).map(fields) : [];
  if (requireSwordDirector) {
    verdict.directorTransitions = directorRows.filter(row=>row.stage.startsWith('performance_') && row.round===String(round.round))
      .map(({stage, openingSerial, stopSource})=>({stage,opening:Number(openingSerial),reason:stopSource??null}));
    // The ordinary sword loadout has no explicit ranged-override name.
    if (report.enduranceRequested!==true || rangedMode || !lateJoint)
      throw Error('the nominated recording is not the focused ordinary sword endurance round');
    if (!verdict.directorTransitions.some(row=>row.stage==='performance_start'))
      throw Error('the nominated sword round did not start an authored director performance');
    if (!verdict.directorTransitions.some(row=>row.stage==='performance_return'))
      throw Error('the nominated sword round did not finish its authored director performance');
  }
  if (rangedJoint && !rangedMode) throw Error('ranged_joint is not an ordinary Bow or Conductor verification receipt');
  if (rangedMode) {
    verdict.recordingScope = rangedJoint ? 'ranged_joint' : 'none';
    verdict.recordingAcceptedByLauncher = false;
    const runtimeLines=readLines(dir,'stdout.log');
    verdict.rangedNative = verifyRangedNative(report,json('inspection.json'),round,runtimeLines,nativeRows);
    const surfaces=runtimeLines.filter(l=>l.startsWith('[ConductorBoltSurface] ')).map(fields);
    if (report.enduranceWeapon==='Conductor' && surfaces.length) {
      const bolt=surfaces.filter(f=>Number(f.creation)===verdict.rangedNative.playerProjectile &&
        f.actor===verdict.rangedNative.player && f.target===verdict.rangedNative.target);
      if (bolt.length!==1 || bolt[0].contact!=='body' || bolt[0].groundMark!=='0' ||
          surfaces.some(f=>f.groundMark!==(f.contact==='ground'?'1':'0')))
        throw Error('splitmoon point impact did not retain the native body/ground presentation split');
      verdict.conductorPointMark={projectile:Number(bolt[0].creation),body:true,groundMark:false,
        actualGroundContacts:surfaces.filter(f=>f.contact==='ground').length,
        actualSolidContacts:surfaces.filter(f=>f.contact==='solid').length};
    }
    if (!rangedJoint || report.exchangeCaptureRequested !== true || round.video.label !== 'link-exchange' ||
        round.video.armFrame != null || !round.video.returnBound || round.video.status !== 'supplemental_window_clip' ||
        !existsSync(join(dir,'link-exchange.mp4')) || !existsSync(join(dir,'link-exchange.video-receipt.json')) ||
        !existsSync(join(dir,'link-exchange.source-timeline.jsonl'))) {
      throw Error('native ranged pair correlated; no sealed, return-bound WGC video for this run');
    }
  }
  if (rangedJoint || lateJoint) {
    if (!round.video.returnBound || round.video.label !== 'link-exchange' || round.video.status !== 'supplemental_window_clip')
      throw Error('no sealed, return-bound WGC clip for this run');
    const video = json('link-exchange.video-receipt.json'), window = video.windowProof;
    if (video.gameBuildSha256 !== report.executableSha256 || window?.pid !== report.pid ||
        window.completion !== 'native_return_window_completed' || window.maxGapSeconds > .15 ||
        !positiveId(window.frameCount) || !positiveId(window.finishReturnFrame) ||
        window.finishReturnFrame !== round.video.finishSignal?.returnFrame || window.finishTail100ns !== 2400000 ||
        window.hwnd !== round.video.ready?.hwnd || window.firstSystem100ns !== round.video.ready?.firstSystem100ns ||
        video.file !== 'link-exchange.mp4' || video.sha256 !== coverageDigest(dir,video.file) ||
        video.sourceTimeline?.file !== 'link-exchange.source-timeline.jsonl' ||
        video.sourceTimeline.sha256 !== coverageDigest(dir,video.sourceTimeline.file)) {
      throw Error('WGC clip/source hash, owner or return-tail receipt mismatch');
    }
  }
  const build = json('arena-build-identity.json');
  if (!build.motionUnchanged || !build.buildUnchanged || !build.saveUnchanged || report.executableSha256 !== build.executableSha256) {
    throw Error('exe, motion or save identity not verified at both boundaries');
  }
  const path = join(dir, `${round.video.label}.source-timeline.jsonl`);
  const rows = readFileSync(path, 'utf8').trim().split(/\r?\n/).map((line) => JSON.parse(line));
  const header = rows.find((r) => r.type === 'source_timeline');
  const anchor = rows.find((r) => r.type === 'ready_clock_anchor');
  const sampleRows = rows.filter((r) => r.type === 'sink_input_sample');
  if (!header || header.version !== 1 || header.pid !== report.pid || !anchor || anchor.bracket100ns > 20000 || !sampleRows.length) {
    throw Error('source identity / QPC to wall-clock anchor not established');
  }
  if ((rangedJoint || lateJoint) && (header.hwnd !== round.video.ready.hwnd ||
      !rows.some((r) => r.type === 'capture_finish_requested' && r.returnFrame === round.video.finishSignal.returnFrame &&
      r.tail100ns === 2400000))) throw Error('same-source capture lacks the owned return request');
  const samples = sampleRows.map((r) => BigInt(r.sourceQpc100ns));
  if (samples.some((t, i) => sampleRows[i].index !== i+1 || (i > 0 && t <= samples[i-1]))) throw Error('unordered or duplicate source samples');
  const utcToSource = (utc) => {
    const ms = Date.parse(utc);
    if (!Number.isFinite(ms)) throw Error('missing native input/observation timestamp');
    return BigInt(anchor.qpc100ns) + (BigInt(ms) + 11644473600000n) * 10000n - BigInt(anchor.utcFileTime);
  };
  const msFromFirst = (time) => Number(time-samples[0])/10000;
  // The input driver reads only the latest observation after asynchronous
  // commands. Recover intervening camera beats from the same raw Bridge
  // stream. Use the driver's wall-clock receipt for clip bounds, not an
  // invented UTC timestamp on a historical engine observation.
  const nativeHistory=nativeRows.filter(o=>o.arenaSession.renderView?.frame===o.frame)
    .map(o=>({kind:'native_camera',frame:o.frame,shot:o.arenaSession.pairCamera,renderView:o.arenaSession.renderView}));
  const nativeLinks=nativeRows.filter(o=>o.arenaSession.weaponReplay && o.arenaSession.renderView?.frame===o.frame)
    .map(o=>({kind:'native_link',frame:o.frame,view:o.arenaSession.weaponReplay}));
  // The first focused run kept the arm frame but the wrapper used `scope`
  // for its descriptive receipt text. Identify it via the real arm boundary.
  const jointOnly = !rangedJoint && (round.video.captureTier === 'joint' || round.video.armFrame != null);
  const smallOnly = round.video.captureTier === 'small';
  if (smallOnly && jointOnly) throw Error('conflicting focused scopes');
  verdict.recordingScope = rangedJoint ? 'ranged_joint' : jointOnly ? 'joint' : smallOnly ? 'small' : 'both';
  if (jointOnly && !hasFocusedArm(round.video.armFrame, nativeLinks, round.weaponAndLink)) {
    throw Error('focused recorder is not bound to the preceding native small followup');
  }
  if (lateJoint && !hasLateJointArm(round.video, nativeLinks, round.video.ready?.frame, round.boss))
    throw Error('focused recorder did not start after real target pressure or a new eligible native major opening');
  for (const tier of rangedJoint || jointOnly ? [2] : smallOnly ? [1] : [1, 2]) {
    const list = round.weaponAndLink;
    const opening = verdict.rangedNative?.opening ?? null;
    const rangedSet = rangedJoint && nativeHistory.find((r) => r.renderView.owner === 'pair' && r.shot?.shot === 'establish' &&
      r.shot.openingSerial === opening);
    const requested = rangedJoint ? rangedSet && list.filter((r) => r.kind === 'call' && r.tier === tier && r.frame < rangedSet.frame)
      .sort((a,b) => b.frame-a.frame)[0] : list.find((r) => r.kind === 'call' && r.tier === tier);
    if (!requested || (jointOnly && requested.frame <= round.video.armFrame)) {
      verdict.cases.push({tier, status: 'call_missing'}); continue;
    }
    if (lateJoint && (requested.frame <= round.video.ready.frame || !hasLiveMajorOffer(nativeLinks,requested.frame))) {
      verdict.cases.push({tier, status:'joint_call_without_fresh_eligible_offer_after_ready'}); continue;
    }
    if (rangedJoint || lateJoint) {
      const id = requested.requestId;
      const hasCommand = readLines(dir,'bridge/commands.jsonl').map(JSON.parse).some((r) => r.requestId === id &&
        r.cmd === 'perform_player_action' && r.action === 'arena_companion_call');
      const hasAccepted = readLines(dir,'bridge/results.jsonl').map(JSON.parse).some((r) => r.requestId === id &&
        r.type === 'command_result' && r.cmd === 'perform_player_action' && r.ok === true);
      if (!id || !hasCommand || !hasAccepted) { verdict.cases.push({tier, status:'call_input_receipt_unverified'}); continue; }
    }
    // One driver poll can see the already-restored camera and the latched
    // Hit result together. Recover the earlier contact observation without
    // assigning wall-clock times to the raw native samples.
    const hit = (rangedJoint ? nativeLinks : [...list,...nativeLinks]).filter((r) => r.frame > requested.frame &&
      (!rangedJoint || r.frame > rangedSet.frame) && r.kind === 'native_link' &&
      r.view.companionTier === tier && r.view.companionPhase === 5 && r.view.companionShot > 0 &&
      r.view.pairCompanionHit && (tier === 1 || r.view.pairPlayerHit) && (!rangedJoint ||
        (r.view.companionShot === verdict.rangedNative.companionProjectile &&
         r.view.pairPlayerSerial === verdict.rangedNative.playerActionSerial))).sort((a,b)=>a.frame-b.frame)[0];
    const pairView = tier === 2 && hit ? inspectPairView(list, requested, hit, round.round, nativeHistory, opening) : null;
    if (pairView && !pairView.together) { verdict.cases.push({tier, status: 'actual_establish_or_pair_view_missing'}); continue; }
    const rest = hit && (tier === 1 ? list.find((r) => r.frame > hit.frame &&
      r.kind === 'native_link' && r.view.companionPhase === 0) : pairView?.rest);
    if (!rest) { verdict.cases.push({tier, status: 'observed_hit_or_return_missing'}); continue; }
    if (tier===2) {
      const framing=verifyGroupFrameSubmissions(groupFrames,round.round,pairView,detailFrames,targetShots);
      if (framing) verdict.groupFraming=framing;
      if (requireStoryboard && !requireBlackStage) verdict.authoredCuts=verifyAuthoredCut(detailFrames,nativeHistory,pairView,hit,round.round);
    }
    if (lateJoint) verdict.swordNative=verifyFocusedSwordContacts(round,pairView.together.shot.openingSerial,hit,readLines(dir,'stdout.log'),nativeRows);
    if (requireBlackStage && tier===2) verdict.blackBox=verifyBlackStage(detailFrames,targetShots,stageSwitches,
      nativeHistory,pairView,hit,round.round,verdict.swordNative.companionProjectile,requireFrontPortrait);
    if (requireSwordDirector && tier===2) {
      const key=pairView.together.shot.openingSerial;
      verdict.swordDirector = readSwordDirector(directorRows,round.round,key);
      const returnedShot = nativeHistory.find(r=>r.frame>hit.frame && r.frame<rest.frame &&
        r.shot?.shot==='return' && r.shot.openingSerial===key && r.renderView.owner==='pair');
      if (!verdict.swordDirector || !returnedShot) throw Error('authored sword round lacks real ordered contacts and rendered handback');
      verdict.swordDirector.returnShotFrame=returnedShot.frame;
      verdict.swordDirector.playableFollowFrame=rest.frame;
      if (requireQueuedDodge) {
        const press=round.queuedDodge;
        const identity=`${round.actor}:${round.actorGeneration}`;
        const focus=directorRows.filter(row=>Number(row.round)===round.round &&
          Number(row.openingSerial)===key && row.player===identity);
        const stages=['performance_buffer_dodge','performance_return','performance_dispatch_dodge'];
        const indices=stages.map(stage=>focus.flatMap((row,i)=>row.stage===stage?[i]:[]));
        const sent=readLines(dir,'bridge/commands.jsonl').map(JSON.parse)
          .filter(r=>r.action==='arena_dodge_press');
        const receipt=readLines(dir,'bridge/results.jsonl').map(JSON.parse)
          .filter(r=>r.requestId===press?.requestId);
        const visible=nativeRows.find(o=>o.frame===press?.frame &&
          o.arenaSession.pairCamera?.openingSerial===key &&
          o.arenaSession.pairCamera.shot==='return' && o.arenaSession.pairCamera.mayBufferExit===true);
        const dodges=round.dodgePresentation.filter(r=>r.round===round.round && r.actor===round.actor &&
          r.generation===round.actorGeneration && r.actionSerial>press?.previousActionSerial &&
          r.firstSubmittedFrame>press?.frame && r.firstSubmittedFrame<=round.video.finishSignal.returnFrame+12 &&
          r.status==='authored_submission_observed');
        if (report.queuedDodgeRequested!==true || press?.opening!==key || !visible ||
            sent.length!==1 || sent[0].requestId!==press?.requestId || receipt.length!==1 || receipt[0].ok!==true ||
            indices.some(set=>set.length!==1) || !(indices[0][0]<indices[1][0]&&indices[1][0]<indices[2][0]) ||
            dodges.length!==1)
          throw Error('missing one-shot exit buffer, ordered native delivery or actual approved Dodge render');
        verdict.queuedDodge={opening:key,pressFrame:press.frame,actionSerial:dodges[0].actionSerial,
          firstSubmittedFrame:dodges[0].firstSubmittedFrame,oneShot:true};
      }
    }
    if ((rangedJoint || lateJoint) && rest.frame > round.video.finishSignal.returnFrame) {
      verdict.cases.push({tier, status:'recorder_stopped_before_observed_return'}); continue;
    }
    const start = utcToSource(requested.sentUtc)-1200000n;
    const end = utcToSource(rest.observedUtc)+1500000n;
    let first = samples.findLastIndex((t) => t <= start);
    const last = samples.findIndex((t) => t >= end);
    const coverage = first >= 0 && last > first ? samples.slice(first,last+1) : [];
    const gaps = coverage.slice(1).map((t,i) => Number(t-coverage[i])/10000);
    const maxGapMs = gaps.length ? Math.max(...gaps) : null;
    if (rangedJoint && report.rangedMidDistanceRequested) {
      verdict.distanceComparison = observeRangedDistance(nativeRows,requested.frame,hit.frame);
      if (verdict.distanceComparison.status !== 'observed_midrange') {
        verdict.cases.push({tier,status:verdict.distanceComparison.status}); continue;
      }
    }
    if (rangedJoint && report.rangedMidDistancePrepositioned) {
      verdict.prepositionedBowOffer=observePrepositionedBowOffer(nativeRows,round,requested);
      if (!verdict.prepositionedBowOffer) { verdict.cases.push({tier,status:'bow_native_preposition_before_offer_unproved'}); continue; }
    }
    verdict.cases.push({tier, status: maxGapMs !== null && maxGapMs <= 150 ? 'source_covered' : 'source_gap_or_missing',
      startMs: msFromFirst(start), endMs: msFromFirst(end), nativeFrames: coverage.length, maxGapMs,
      hitFrame: hit.frame, returnReadFrame: rest.frame, ...(tier === 2 ? {jointViewFrame:pairView.together.frame,
        impactViewFrame:pairView.impact?.frame ?? null} : {})});
  }
  verdict.recordingAcceptedByLauncher = round.video.status === 'supplemental_window_clip' && existsSync(join(dir, `${round.video.label}.mp4`));
  verdict.status = verdict.cases.every((r) => r.status === 'source_covered') ?
    (rangedJoint ? 'ranged_joint_source_window_covered' : jointOnly ? 'joint_source_window_covered' :
      smallOnly ? 'small_source_window_covered' : 'both_source_windows_covered') : 'incomplete';
} catch (error) { verdict.reason = error.message; }
console.log(JSON.stringify(verdict, null, 2));
process.exitCode = ['both_source_windows_covered','joint_source_window_covered','small_source_window_covered',
  'ranged_joint_source_window_covered'].includes(verdict.status) ? 0 : 1;

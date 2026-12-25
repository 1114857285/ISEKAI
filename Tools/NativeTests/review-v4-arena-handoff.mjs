// Independent, read-only review of one owned ordinary-arena V4 session.
// Usage: node Tools/NativeTests/review-v4-arena-handoff.mjs <session>
//        [--require-video] [--require-queued-dodge] [--expect-side-threat]
//        node Tools/NativeTests/review-v4-arena-handoff.mjs --self-test
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';

const TAKE = 'wayfarer_nia_shield_bow_v4';
const CLIPS = { lead: 'player-wayfarer-v4-pair-motion', partner: 'nia-rainpaw-v4-pair-motion' };
const identity = (id, generation) => `${id}:${generation}`;
const entity = x => identity(x?.id, x?.generation);
const id = x => Number.isSafeInteger(x) && x > 0;
const point = p => Array.isArray(p) && p.length === 3 && p.every(Number.isFinite);
const int = x => Number(x);
const status = (ok, reason) => { if (!ok) throw new Error(reason); };
const unique = (values, message) => { status(values.length === 1, message); return values[0]; };
const fields = line => Object.fromEntries([...line.matchAll(/(?:^|\s)([A-Za-z0-9_]+)=([^\s]+)/g)]
  .map(([, key, value]) => [key, value]));
const timeline = lines => lines.map((line, i) => ({
  i, tag: /^\[([^\]]+)\]/.exec(line)?.[1], ...fields(line),
}));
const matches = (r, keys) => Object.entries(keys).every(([key, value]) => r?.[key] === String(value));
const roundMarks = ['ownedRoots', 'ownedProjectiles', 'hierarchyResidual', 'projectileResidual'];
const exactPosition = (a, b) => point(a) && point(b) && a.every((x, i) => x === b[i]);
const hpClose = (a, b) => Number.isFinite(a) && Number.isFinite(Number(b)) && Math.abs(a - Number(b)) <= 0.011;

function readEvent(data, round, key, actionSerial, projectileSerial, registered) {
  const match = e => e.type === 'CombatDamage' && e.combatAction === key.action &&
    identity(e.actor, e.actorGeneration) === key.source &&
    identity(e.target, e.targetGeneration) === key.target &&
    e.actionSerial === actionSerial && e.projectileSerial === projectileSerial &&
    e.hasContact === true && point(e.contactPoint) && e.hasHealthDelta === true &&
    hpClose(e.healthBefore, registered.hpBefore) && hpClose(e.healthAfter, registered.hpAfter) &&
    e.healthAfter < e.healthBefore && e.sequence > round.startSequence;
  const event = unique(round.nativeEvents.filter(match), `missing unique real ${key.action} damage with exact participants, serials, contact and HP delta`);
  status(data.rows.some(o => o.recentGameplayEvents?.some(e => match(e) && e.sequence === event.sequence &&
    exactPosition(e.contactPoint, event.contactPoint))), `missing original observation for ${key.action} damage`);
  return event;
}

function review(data, options = {}) {
  const { report, inspection, build } = data;
  const sha = x => typeof x === 'string' && /^[A-Fa-f0-9]{64}$/.test(x);
  status(sha(report.executableSha256) && report.executableSha256 === build.executableSha256 &&
    report.executableSha256 === inspection.sha256 && report.pid === inspection.pid &&
    inspection.normalPresentation === true &&
    ['buildUnchanged', 'saveUnchanged', 'motionUnchanged', 'defaultUnchanged', 'pairAssetsUnchanged']
      .every(k => build[k] === true), 'ordinary arena build/session or protected asset identity mismatch');
  status(report.status !== 'stopped_on_first_error', `ordinary runner stopped: ${report.firstError || 'unknown error'}`);
  const round = report.rounds?.[0];
  status(id(round?.round) && id(round?.actor) && id(round?.actorGeneration) &&
    id(round?.boss?.id) && id(round?.boss?.generation) && id(round?.companion?.id) &&
    id(round?.companion?.generation) && roundMarks.every(key => round.terminal?.[key] === 0),
  'round participants or zero-residue end not independently identified');
  const cast = { player: identity(round.actor, round.actorGeneration), nia: entity(round.companion), target: entity(round.boss) };
  status(new Set(Object.values(cast)).size === 3, 'arena identities overlap');
  const byTag = tag => data.logs.filter(r => r.tag === tag);
  const director = byTag('NiaFollowup').filter(r => matches(r, { round: round.round, tier: 'combo', ...cast }));
  const ends = director.filter(r => r.stage === (options.sideThreat ? 'performance_aborted' : 'performance_return'));
  const end = unique(ends, 'missing unique native performance end for the expected case');
  const opening = int(end.openingSerial);
  status(id(opening), 'missing native opening identity');
  const events = director.filter(r => int(r.openingSerial) === opening);
  const one = stage => unique(events.filter(r => r.stage === stage), `missing unique native ${stage} for opening ${opening}`);
  const start = one('performance_start');
  status(start.i < end.i && start.take === TAKE, 'native admission is not the V4 shield/bow take (old R9 does not qualify)');
  const sameRound = data.rows.filter(o => o.type === 'observation' && o.arenaSession?.active === true &&
    o.arenaSession.owned === true && o.arenaSession.sessionId === round.round &&
    identity(o.player?.entity, o.arenaSession.playerGeneration) === cast.player &&
    o.fieldEncounter?.active === true && o.fieldEncounter.enemies?.some(e => entity(e) === cast.target) &&
    entity(o.fieldEncounter.companion) === cast.nia && o.arenaSession.renderView?.frame === o.frame &&
    o.arenaSession.renderView.round === round.round);
  const visual = sameRound.filter(o => o.arenaSession.pairCamera?.frame === o.frame &&
    o.arenaSession.pairCamera.openingSerial === opening);
  const shot = (kind, after = 0) => visual.find(o => o.frame > after && o.arenaSession.renderView.owner === 'pair' &&
    point(o.arenaSession.renderView.eye) && o.arenaSession.pairCamera.shot === kind);
  const ordinary = (after, requireOpening = true) => (requireOpening ? visual : sameRound)
    .find(o => o.frame > after && o.arenaSession.renderView.owner === 'ordinary_follow' &&
      o.arenaSession.pairCamera?.blackStage !== true && point(o.arenaSession.renderView.eye));
  const trace = (tag, extra) => byTag(tag).filter(r => matches(r, { round: round.round, opening, ...extra }));

  if (options.sideThreat) {
    status(inspection.arenaNiaSideThreatWitness === true, 'not the owned side-threat case');
    const threat = trace('NiaPairThreat', { player: cast.player, target: cast.target })
      .find(r => id(int(r.frame)) && /^\d+:\d+$/.test(r.threat ?? '') &&
        !Object.values(cast).includes(r.threat) && int(r.distance) > 0 &&
        sameRound.some(o => o.fieldEncounter.enemies.some(e => entity(e) === r.threat)));
    status(threat && threat.i < end.i, 'missing original side-threat identity before cancellation');
    status(!events.some(r => r.stage === 'combo_hit' || (r.i > end.i && ['released', 'hit', 'player_hit'].includes(r.stage))),
      'an aborted opening registered a late action or completed combo');
    status(end.niaHit === '0' && end.projectile === '0', 'this abort was not witnessed before firing; do not infer an in-flight result');
    const out = ordinary(int(threat.frame), false);
    status(out, 'same battle never visibly regained ordinary follow after the abort');
    return { status: 'side_threat_cancel_verified', take: TAKE, cast, opening, threat: threat.threat, threatFrame: int(threat.frame),
      nativeReason: end.stopSource ?? null, preAbortLeadContact: end.playerHit === '1', ordinaryFrame: out.frame };
  }

  status(!events.some(r => ['performance_aborted', 'performance_declined'].includes(r.stage)),
    'successful candidate was declined or aborted');
  const called = one('called'), shove = one('player_hit'), fired = one('released'), hit = one('combo_hit');
  const playerSerial = int(shove.playerSerial), niaSerial = int(fired.serial), projectile = int(fired.projectile);
  status(start.i <= called.i && called.i < shove.i && shove.i < fired.i && fired.i < hit.i && hit.i < end.i &&
    id(playerSerial) && id(niaSerial) && id(projectile) &&
    matches(shove, { playerHit: 1, playerProjectile: 0 }) &&
    matches(fired, { playerSerial, playerHit: 1, niaHit: 0, playerProjectile: 0 }) &&
    matches(hit, { playerSerial, serial: niaSerial, projectile, playerHit: 1, niaHit: 1 }) &&
    matches(end, { playerSerial, serial: niaSerial, projectile, playerHit: 1, niaHit: 1 }) &&
    int(shove.swordOrBowAt) > 0 && int(hit.niaAt) > int(shove.swordOrBowAt),
  'V4 native director did not order shield, release, real arrow result and return');
  const shieldContact = unique(byTag('CharacterMeleeContact').filter(r =>
    matches(r, { source: cast.player, target: cast.target, serial: playerSerial, action: 'ShieldShove' })),
  'actual ShieldShove surface contact absent (old Light1 takes do not qualify)');
  status(called.i < shieldContact.i && shieldContact.i < shove.i && hpClose(int(shieldContact.hpBefore), shove.hpBefore) &&
    int(shieldContact.stun) > 0 && int(shieldContact.damage) > 0,
  'native ShieldShove contact does not precede its registered opening or has no stagger');
  const damage = readEvent({ ...data, rows: sameRound }, round, { action: 'ShieldShove', source: cast.player, target: cast.target },
    playerSerial, 0, shove);
  const damageByArrow = readEvent({ ...data, rows: sameRound }, round, { action: 'EnemyShoot', source: cast.nia, target: cast.target },
    niaSerial, projectile, hit);
  status(damage.sequence < damageByArrow.sequence, 'projectile damage did not follow shield damage');
  const plant = unique(trace('NiaV4Plant', cast), 'missing unique V4 motor plant of the actual partner and target');
  status(shove.i < plant.i && plant.i < fired.i && plant.grounded === '1' &&
    /^\d+$/.test(plant.support ?? '') && BigInt(plant.support) > 0n &&
    Number.isFinite(int(plant.distance)) && int(plant.distance) >= 0.10,
  'V4 plant did not prove movement on real supporting ground after the shield');
  const launch = unique(byTag('CombatProjectileRelease').filter(r =>
    matches(r, { actor: cast.nia, serial: niaSerial, socket: 'bone', emitted: 1, kind: 0 })),
  'missing real bow-socket arrow release for this action');
  status(plant.i < launch.i && launch.i <= fired.i, 'arrow spawned before the partner planted or after release registration');

  const lead = shot('establish'), pair = lead && shot('together', lead.frame);
  const archer = pair && shot('draw', pair.frame);
  const receiver = archer && shot('impact', archer.frame);
  const handback = receiver && shot('return', receiver.frame);
  const out = handback && ordinary(handback.frame);
  status(lead && pair && archer && receiver && handback && out &&
    visual.some(o => o.frame >= receiver.frame && o.frame <= out.frame &&
      o.arenaSession.weaponReplay?.pairPlayerSerial === playerSerial &&
      o.arenaSession.weaponReplay.pairPlayerHit === true &&
      o.arenaSession.weaponReplay.pairCompanionHit === true &&
      o.arenaSession.weaponReplay.companionShot === projectile),
  'no same-opening, same-frame native sequence from lead through draw/impact, return and ordinary view');
  const stage = trace('NiaPairStage', {});
  const stageIn = unique(stage.filter(r => r.active === '1'), 'black stage did not enter once');
  const stageOut = unique(stage.filter(r => r.active === '0'), 'black stage did not leave once');
  status(int(stageIn.frame) >= lead.frame - 12 && int(stageIn.frame) <= archer.frame &&
    int(stageOut.frame) > receiver.frame && int(stageOut.frame) <= out.frame &&
    archer.arenaSession.pairCamera.blackStage === true && receiver.arenaSession.pairCamera.blackStage === true,
  'black stage lifetime disagrees with live shot/handback sequence');
  const track = (role, actor, from, to) => trace('PairV4Pose', { role, actor, clip: CLIPS[role] })
    .filter(r => (r.take == null || r.take === TAKE) && int(r.frame) >= from && int(r.frame) <= to &&
      Number.isFinite(int(r.authoredFrame)) && int(r.authoredFrame) >= 1 && int(r.authoredFrame) <= 84);
  const leadPoses = track('lead', cast.player, Math.min(lead.frame, int(stageIn.frame)), pair.frame + 12);
  const niaPoses = track('partner', cast.nia, pair.frame, receiver.frame + 4);
  status(leadPoses.length > 0 && niaPoses.length > 0,
    'both new V4 render tracks were not sampled for their bound live actors');
  const beforeCall = round.weaponAndLink.filter(r => r.kind === 'call' && r.tier === 2 && r.frame < lead.frame &&
    sameRound.some(o => o.frame === r.frame && o.arenaSession.weaponReplay?.companionTier === 2 &&
      o.arenaSession.weaponReplay.companionPhase === 1 && o.arenaSession.weaponReplay.mayCall === true)).at(-1);
  status(beforeCall?.requestId && data.commands.some(r => r.requestId === beforeCall.requestId &&
    r.cmd === 'perform_player_action' && r.action === 'arena_companion_call') &&
    data.results.some(r => r.requestId === beforeCall.requestId && r.cmd === 'perform_player_action' && r.ok === true),
  'no actual accepted ordinary large-combo input bound to a fresh eligible frame');
  const output = { status: 'native_v4_handoff_verified', take: TAKE, cast, opening,
    shieldDamageSequence: damage.sequence, shieldActionSerial: playerSerial, niaGroundSupport: plant.support,
    niaMovementMeters: int(plant.distance), niaActionSerial: niaSerial, projectile, arrowDamageSequence: damageByArrow.sequence,
    shots: { establish: lead.frame, together: pair.frame, draw: archer.frame, impact: receiver.frame,
      return: handback.frame, ordinary: out.frame }, stage: { in: int(stageIn.frame), out: int(stageOut.frame) },
    renderTrackSamples: { lead: leadPoses.length, partner: niaPoses.length } };
  if (options.queuedDodge) {
    const press = round.queuedDodge;
    const buffered = one('performance_buffer_dodge'), dispatched = one('performance_dispatch_dodge');
    status(report.queuedDodgeRequested === true && press?.opening === opening && buffered.i < end.i && end.i < dispatched.i &&
      visual.some(o => o.frame === press.frame && o.arenaSession.pairCamera.shot === 'return' &&
        o.arenaSession.pairCamera.mayBufferExit === true) &&
      data.commands.some(r => r.requestId === press.requestId && r.action === 'arena_dodge_press') &&
      data.results.some(r => r.requestId === press.requestId && r.ok === true), 'queued dodge lacked real return input/delivery');
    const played = unique(round.dodgePresentation.filter(r => r.round === round.round &&
      identity(r.actor, r.generation) === cast.player && r.actionSerial > press.previousActionSerial &&
      r.firstSubmittedFrame > press.frame && r.firstSubmittedFrame <= out.frame + 12 &&
      r.status === 'authored_submission_observed'), 'queued dodge did not actually play on the new ordinary view');
    output.dodge = { frame: played.firstSubmittedFrame, serial: played.actionSerial };
  }
  if (options.video) output.recording = options.video(round, beforeCall, out.frame);
  return output;
}

function openEvidence(dir) {
  const text = name => readFileSync(join(dir, name), 'utf8').replace(/^\uFEFF/, '');
  const json = name => JSON.parse(text(name));
  const lines = name => text(name).split(/\r?\n/).filter(line => line.trim().length > 0);
  const jsonl = name => lines(name).map(line => JSON.parse(line));
  const digest = name => createHash('sha256').update(readFileSync(join(dir, name))).digest('hex').toUpperCase();
  const report = json('adventurer-boss-auto.json'), inspection = json('inspection.json');
  const video = (round, input, ordinaryFrame) => {
    const receipt = json('link-exchange.video-receipt.json');
    const source = jsonl('link-exchange.source-timeline.jsonl');
    const header = source.find(r => r.type === 'source_timeline');
    const clock = source.find(r => r.type === 'ready_clock_anchor');
    const finish = source.find(r => r.type === 'capture_finish_requested');
    const frames = source.filter(r => r.type === 'sink_input_sample');
    const proof = receipt.windowProof;
    status(round.video?.status === 'supplemental_window_clip' && round.video.returnBound === true &&
      receipt.file === 'link-exchange.mp4' && receipt.sha256 === digest(receipt.file) &&
      receipt.sourceTimeline?.file === 'link-exchange.source-timeline.jsonl' &&
      receipt.sourceTimeline.sha256 === digest(receipt.sourceTimeline.file) &&
      receipt.gameBuildSha256 === report.executableSha256 && proof?.pid === report.pid &&
      header?.version === 1 && header.pid === report.pid && header.hwnd === proof.hwnd &&
      header.creationFileTime === proof.runCreatedFileTime && header.hwnd === round.video.ready?.hwnd &&
      clock && clock.bracket100ns <= 20000 && finish?.tail100ns === 2400000 &&
      finish?.returnFrame === round.video.finishSignal?.returnFrame && finish.returnFrame >= ordinaryFrame &&
      frames.length > 1, 'missing hash-pinned WGC clip, exact fresh source and actual post-return capture tail');
    const samples = frames.map((r, i) => {
      status(r.index === i + 1, 'source recorder index gap');
      return BigInt(r.sourceQpc100ns);
    });
    const requestMs = Date.parse(input.sentUtc);
    status(Number.isFinite(requestMs), 'ordinary input timestamp cannot be bound to the source clock');
    const inputQpc = BigInt(clock.qpc100ns) + (BigInt(requestMs) + 11644473600000n) * 10000n - BigInt(clock.utcFileTime);
    const startIndex = samples.findLastIndex(qpc => qpc <= inputQpc - 1200000n);
    const endIndex = samples.findIndex(qpc => qpc >= BigInt(finish.observedQpc100ns) + 1500000n);
    status(startIndex >= 0 && endIndex > startIndex && samples.every((qpc, i) => i === 0 || qpc > samples[i-1]),
      'source timestamps do not span input pre-roll and handback');
    const slice = samples.slice(startIndex, endIndex + 1);
    const maxGapMs = Math.max(...slice.slice(1).map((qpc, i) => Number(qpc - slice[i]) / 10000));
    status(maxGapMs <= 150, 'missing continuous source frames between confirmation and handback');
    return { sourceFrames: slice.length, maxGapMs, proof: receipt.file, meaning: 'source coverage only; not aesthetic review' };
  };
  return { report, inspection, build: json('arena-build-identity.json'), video,
    rows: jsonl('bridge/observe.jsonl'), commands: jsonl('bridge/commands.jsonl'),
    results: jsonl('bridge/results.jsonl'), logs: timeline(lines('stdout.log')) };
}

// Compact fabricated fixture only checks the reviewer's logic. It is not a
// runtime simulation, recorded V4 proof, or permission to test invisibly.
function selfTest() {
  const h = 'A'.repeat(64), opening = 4;
  const hero = { id: 2, generation: 1 }, nia = { id: 3, generation: 2 }, target = { id: 4, generation: 7 };
  const lead = { sequence: 32, type: 'CombatDamage', combatAction: 'ShieldShove', actor: 2, actorGeneration: 1,
    target: 4, targetGeneration: 7, actionSerial: 7, projectileSerial: 0, hasContact: true, contactPoint: [1, 2, 3],
    hasHealthDelta: true, healthBefore: 90, healthAfter: 75 };
  const arrow = { ...lead, sequence: 34, combatAction: 'EnemyShoot', actor: 3, actorGeneration: 2, actionSerial: 8,
    projectileSerial: 17, healthBefore: 75, healthAfter: 56 };
  const word = `round=1 player=${entity(hero)} nia=${entity(nia)} target=${entity(target)}`;
  const e = (stage, attrs = '') => `[NiaFollowup] ${word} openingSerial=4 tier=combo stage=${stage} take=${TAKE} ${attrs}`;
  const a = (frame, shot, owner = 'pair') => ({
    frame, type: 'observation', player: { entity: 2 }, fieldEncounter: { active: true, companion: nia, enemies: [target] },
    arenaSession: { active: true, owned: true, sessionId: 1, playerGeneration: 1,
      renderView: { frame, round: 1, owner, eye: [0, 1, 2] },
      pairCamera: { frame, shot, openingSerial: opening, blackStage: !['return', 'gameplay', 'offer'].includes(shot) },
      weaponReplay: frame === 1 ? { companionTier: 2, companionPhase: 1, mayCall: true } :
        { pairPlayerSerial: 7, pairPlayerHit: true, pairCompanionHit: true, companionShot: 17 } },
    recentGameplayEvents: frame === 6 ? [lead, arrow] : [],
  });
  const data = {
    report: { executableSha256: h, pid: 30, rounds: [{ round: 1, actor: 2, actorGeneration: 1, boss: target,
      companion: nia, startSequence: 1, terminal: { ownedRoots: 0, ownedProjectiles: 0, hierarchyResidual: 0, projectileResidual: 0 },
      nativeEvents: [lead, arrow], weaponAndLink: [{ kind: 'call', tier: 2, frame: 1, requestId: 'test' }] }] },
    inspection: { sha256: h, pid: 30, normalPresentation: true },
    build: { executableSha256: h, buildUnchanged: true, saveUnchanged: true, motionUnchanged: true,
      defaultUnchanged: true, pairAssetsUnchanged: true },
    logs: timeline([e('performance_start'), e('called'),
      '[NiaPairStage] round=1 opening=4 frame=2 active=1',
      `[PairV4Pose] round=1 opening=4 frame=2 role=lead actor=2:1 clip=${CLIPS.lead} authoredFrame=4`,
      '[CharacterMeleeContact] action=ShieldShove serial=7 source=2:1 target=4:7 hpBefore=90.00 damage=15.00 stun=0.1000',
      e('player_hit', 'playerSerial=7 playerProjectile=0 playerHit=1 hpBefore=90 hpAfter=75 swordOrBowAt=1'),
      `[NiaV4Plant] ${word} opening=4 grounded=1 support=4294967297 distance=.4`,
      `[PairV4Pose] round=1 opening=4 frame=4 role=partner actor=3:2 clip=${CLIPS.partner} authoredFrame=37`,
      '[CombatProjectileRelease] actor=3:2 serial=8 kind=0 socket=bone emitted=1',
      e('released','playerSerial=7 serial=8 projectile=17 playerProjectile=0 playerHit=1 niaHit=0'),
      e('combo_hit','playerSerial=7 serial=8 projectile=17 hpBefore=75 hpAfter=56 playerHit=1 niaHit=1 niaAt=2'),
      '[NiaPairStage] round=1 opening=4 frame=7 active=0',
      e('performance_return','playerSerial=7 serial=8 projectile=17 playerHit=1 niaHit=1')]),
    rows: [a(1, 'offer', 'ordinary_follow'), a(2, 'establish'), a(3, 'together'), a(4, 'draw'),
      a(5, 'flight'), a(6, 'impact'), a(7, 'return'), a(8, 'gameplay', 'ordinary_follow')],
    commands: [{ requestId: 'test', cmd: 'perform_player_action', action: 'arena_companion_call' }],
    results: [{ requestId: 'test', cmd: 'perform_player_action', ok: true }],
  };
  assert.equal(review(data).status, 'native_v4_handoff_verified');
  const invalid = (modify, error) => { const bad = structuredClone(data); modify(bad); assert.throws(() => review(bad), error); };
  invalid(d => { d.logs.find(r => r.stage === 'performance_start').take = 'wayfarer_nia_sword_bow_r9'; }, /not the V4/);
  invalid(d => { d.logs.find(r => r.tag === 'CharacterMeleeContact').action = 'Light1'; }, /ShieldShove surface/);
  invalid(d => { d.logs.find(r => r.tag === 'NiaV4Plant').support = '0'; }, /supporting ground/);
  invalid(d => { d.logs.find(r => r.tag === 'NiaV4Plant').distance = '0.0'; }, /supporting ground/);
  invalid(d => { d.logs.find(r => r.tag === 'CombatProjectileRelease').actor = '3:1'; }, /bow-socket/);
  invalid(d => { d.rows.pop(); }, /native sequence.*ordinary view/);
  invalid(d => { d.rows[5].recentGameplayEvents = []; }, /original observation/);
  invalid(d => { d.logs.find(r => r.role === 'partner').clip = 'NiaPairSet'; }, /render tracks/);
  const negative = structuredClone(data);
  negative.inspection.arenaNiaSideThreatWitness = true;
  negative.rows.forEach(r => r.fieldEncounter.enemies.push({ id: 5, generation: 3 }));
  negative.logs = timeline([e('performance_start'), e('called'),
    '[NiaPairThreat] round=1 opening=4 frame=4 player=2:1 target=4:7 threat=5:3 distance=3.69',
    e('performance_aborted', 'stopSource=view_lost playerHit=0 niaHit=0 projectile=0')]);
  assert.equal(review(negative, { sideThreat: true }).status, 'side_threat_cancel_verified');
  negative.logs.push(...timeline([e('combo_hit', 'niaHit=1 projectile=17')]));
  assert.throws(() => review(negative, { sideThreat: true }), /aborted opening/);
  console.log('V4 review fixture checks passed; no game execution or new runtime evidence.');
}

try {
  const [dir, ...flags] = process.argv.slice(2);
  if (dir === '--self-test' && flags.length === 0) selfTest();
  else {
    status(dir && !dir.startsWith('--') && flags.every(flag =>
      ['--require-video', '--require-queued-dodge', '--expect-side-threat'].includes(flag)),
    'usage: review-v4-arena-handoff.mjs <session> [--require-video] [--require-queued-dodge] [--expect-side-threat]');
    const data = openEvidence(dir), sideThreat = flags.includes('--expect-side-threat');
    status(!sideThreat || flags.length === 1, 'side-threat review is a separate negative case');
    const result = review(data, { sideThreat, queuedDodge: flags.includes('--require-queued-dodge'),
      video: flags.includes('--require-video') ? data.video : null });
    console.log(JSON.stringify({ ...result, scope: 'same native arena session only; not artistic approval or frame-rate qualification' }, null, 2));
  }
} catch (error) {
  console.log(JSON.stringify({ status: 'incomplete', reason: error.message }, null, 2));
  process.exitCode = 1;
}

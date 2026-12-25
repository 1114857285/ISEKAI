import assert from 'node:assert/strict';
import { createReadStream } from 'node:fs';
import { createInterface } from 'node:readline';

const MAX_WINDOW_FRAMES = 1200; // a bounded combat probe, not a whole battle or FPS test
const id = v => Number.isSafeInteger(v) && v > 0;
const vector = v => Array.isArray(v) && v.length === 3 && v.every(Number.isFinite);
const scope = e => [e.worldEpoch, e.playerId, e.playerGeneration, e.domain, e.domainVisit, e.party, e.fieldBaseline, e.baselineSequence].join('/');

export function checkVisit({ before, after, mode, weapon }) {
  const base = before?.playerCombatEvidence, end = after?.playerCombatEvidence;
  if (!base || !end) return { status: 'missing_native_visit' };
  const expectedDomain = mode === 'legion' ? 'Campaign' : mode === 'siege' ? 'CloudbreakPractice' : '';
  if (base.domain !== expectedDomain || scope(base) !== scope(end) ||
      (mode === 'legion' ? base.domainVisit !== 0 || !id(base.party) : !id(base.domainVisit) || base.party !== 0) ||
      !id(base.playerId) || !id(base.playerGeneration) || before.player?.entity !== base.playerId ||
      after.player?.entity !== base.playerId || !id(before.frame) || after.frame <= before.frame ||
      after.frame - before.frame > MAX_WINDOW_FRAMES) return { status: 'identity_or_window_changed' };
  if (end.missedSourceEvents !== base.missedSourceEvents || end.evictedPlayerEvents !== base.evictedPlayerEvents ||
      !Number.isSafeInteger(base.cursor) || end.cursor <= base.cursor) return { status: 'history_gap_or_no_events' };
  const events = (end.recent ?? []).filter(e => e.sequence > base.cursor && e.sequence <= end.cursor &&
    e.domain === end.domain && e.domainVisit === end.domainVisit && e.actor === end.playerId &&
    e.actorGeneration === end.playerGeneration);
  const actions = weapon === 'bow' ? ['PlayerShoot'] : weapon === 'sword' ? ['Light1', 'SwordThrust', 'ShieldShove'] : [];
  for (const hit of events) {
    if (hit.type !== 'CombatDamage' || !hit.hasHealthDelta || !hit.hasContact || !vector(hit.contactPoint) ||
        !Number.isFinite(hit.healthBefore) || !Number.isFinite(hit.healthAfter) || hit.healthBefore <= hit.healthAfter ||
        !id(hit.target) || hit.target === end.playerId || !id(hit.targetGeneration) || !actions.includes(hit.combatAction) ||
        !id(hit.actionSerial)) continue;
    const start = events.find(e => e.type === 'CombatActionStarted' && e.combatAction === hit.combatAction &&
      e.actionSerial === hit.actionSerial && e.sequence < hit.sequence);
    if (!start) continue;
    if (weapon === 'sword' && hit.impactDelivery !== 'Melee') continue;
    if (weapon === 'bow' && (hit.impactDelivery !== 'Projectile' || !id(hit.projectileSerial) ||
        hit.projectileSerial !== hit.creationSerial || !vector(hit.playerArrowRelease?.origin) ||
        !vector(hit.playerArrowRelease?.shooterFeet))) continue;
    return { status: 'native_player_damage', mode, weapon, frames: [before.frame, after.frame],
      worldEpoch: end.worldEpoch, domain: end.domain, domainVisit: end.domainVisit, party: end.party, start, hit };
  }
  return { status: 'no_confirmed_player_damage' };
}

function selfTest() {
  for (const mode of ['legion', 'siege']) for (const weapon of ['sword', 'bow']) {
    const bow = weapon === 'bow', campaign = mode === 'legion';
    const scope = { worldEpoch: 1, playerId: 2, playerGeneration: 7, domain: campaign ? 'Campaign' : 'CloudbreakPractice',
      domainVisit: campaign ? 0 : 63, party: campaign ? 25 : 0, fieldBaseline: 39, baselineSequence: 40,
      cursor: 41, missedSourceEvents: 0, evictedPlayerEvents: 0, recent: [] };
    const source = { actor: 2, actorGeneration: 7, actionSerial: 11, combatAction: bow ? 'PlayerShoot' : 'SwordThrust',
      domain: scope.domain, domainVisit: scope.domainVisit };
    const action = { ...source, type: 'CombatActionStarted', sequence: 44 };
    const damage = { ...source, sequence: 53, type: 'CombatDamage', target: 3, targetGeneration: 1,
      impactDelivery: bow ? 'Projectile' : 'Melee', projectileSerial: bow ? 35 : 0, creationSerial: 35,
      hasContact: true, contactPoint: [1, 2, 3], hasHealthDelta: true, healthBefore: 90, healthAfter: 76,
      playerArrowRelease: bow ? { origin: [1, 2, 1], shooterFeet: [1, 1, 1] } : null };
    const before = { frame: 12, player: { entity: 2 }, playerCombatEvidence: scope };
    const reviewing = (rows, changes = {}) => checkVisit({ before, after: { frame: 100, player: { entity: 2 },
      playerCombatEvidence: { ...scope, cursor: 63, recent: rows, ...changes } }, mode, weapon }).status;
    assert.equal(reviewing([action, damage]), 'native_player_damage');
    assert.equal(reviewing([action, { ...damage, actor: 77 }]), 'no_confirmed_player_damage');
    assert.equal(reviewing([action, { ...damage, actorGeneration: 1 }]), 'no_confirmed_player_damage');
    assert.equal(reviewing([action, { ...damage, domainVisit: 999 }]), 'no_confirmed_player_damage');
    assert.equal(reviewing([action, { ...damage, healthAfter: 90 }]), 'no_confirmed_player_damage');
    assert.equal(reviewing([action, { ...damage, actionSerial: 24 }]), 'no_confirmed_player_damage');
    assert.equal(reviewing([damage]), 'no_confirmed_player_damage');
    assert.equal(reviewing([action, damage], { missedSourceEvents: 1 }), 'history_gap_or_no_events');
    assert.equal(reviewing([action, damage], { playerGeneration: 8 }), 'identity_or_window_changed');
    if (bow) assert.equal(reviewing([action, { ...damage, playerArrowRelease: null }]), 'no_confirmed_player_damage');
  }
  console.log('Cross-mode review self-check: exact player, generation, visit, action, contact and damage; no missing history or anonymous arrow.');
}

if (process.argv[2] === '--self-check') selfTest();
else if (process.argv.length === 6) {
  const [, , file, mode, weapon, frameText] = process.argv;
  const frame = Number(frameText);
  if (!id(frame) || !['legion', 'siege'].includes(mode) || !['sword', 'bow'].includes(weapon)) throw new Error('Expected a valid mode, weapon and observed pre-input frame.');
  let before, result = { status: 'pre_input_frame_missing' };
  for await (const line of createInterface({ input: createReadStream(file), crlfDelay: Infinity })) {
    let current;
    try { current = JSON.parse(line.replace(/^\uFEFF/, '')); } catch { continue; }
    if (current.type !== 'observation') continue;
    if (!before && current.frame === frame) { before = current; continue; }
    if (!before || current.frame <= frame) continue;
    if (current.frame - frame > MAX_WINDOW_FRAMES) break;
    result = checkVisit({ before, after: current, mode, weapon });
    if (['native_player_damage', 'identity_or_window_changed', 'missing_native_visit'].includes(result.status)) break;
  }
  console.log(JSON.stringify(result, null, 2));
  if (result.status !== 'native_player_damage') process.exitCode = 1;
} else if (process.argv[1]?.endsWith('review-player-combat-visit.mjs')) {
  console.error('Usage: node review-player-combat-visit.mjs <observe.jsonl> <legion|siege> <sword|bow> <pre-input frame>');
  process.exitCode = 2;
}

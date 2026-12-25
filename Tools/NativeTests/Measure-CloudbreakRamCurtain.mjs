import { createReadStream, existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { createInterface } from 'node:readline';

const [dir] = process.argv.slice(2);
if (!dir) throw new Error('Usage: node Measure-CloudbreakRamCurtain.mjs <closed owned session>');
const read = path => readFileSync(join(dir, path), 'utf8').replace(/^\uFEFF/, '');
const receipt = JSON.parse(read('arena-siege-auto.json'));
const witness = receipt.ramCurtainContact;
const closed = read('field-monitor.closed').trim().split(/\s+/);
if (receipt.side !== 'attackers' || receipt.status !== 'observation_window_complete' ||
    witness?.status !== 'observed_hold_then_resume' || +closed[0] !== receipt.pid ||
    existsSync(join(dir, 'field-monitor.failed')))
    throw new Error('No completed, visible, ordinary curtain-contact run for this PID.');

const { actor, ram, hold, relief, resumed } = witness;
const marchKey = `${ram.id}:${ram.generation}`;
const commands = read('bridge/commands.jsonl').trim().split(/\r?\n/).map(line => JSON.parse(line));
const authorizedOrder = [...receipt.requests.map(r => r.id), ...witness.legs.map(l => l.request), relief.request];
if (witness.legs.length !== 3 || witness.legs.some(l => !l.reached?.grounded) ||
    commands.length !== authorizedOrder.length || commands.some((c,i) => c.requestId !== authorizedOrder[i]) ||
    commands.slice(receipt.requests.length).some(c => c.cmd !== 'move_player_to_point' || c.sprint !== false))
    throw new Error('Ordinary launch, three walked legs and one relief input are required; unexpected command in the session.');

const rows = new Map();
let nativeSession, previousFrame = -1;
for await (const line of createInterface({ input: createReadStream(join(dir, 'runtime/snapshots.jsonl')), crlfDelay: Infinity })) {
    const { frameId, sessionId, summary } = JSON.parse(line);
    const b = summary?.cloudbreakBattle;
    if (!b || b.phase !== 'fighting') continue;
    const p = summary.player, s = b.stations[0];
    if (!sessionId || (nativeSession && sessionId !== nativeSession) || frameId <= previousFrame ||
        b.visitId !== receipt.visitId || b.roundId !== receipt.visitId || b.side !== receipt.side ||
        b.attackInitial !== 144 || b.defenseInitial !== 96 || p.entity !== actor ||
        `${s.device.id}:${s.device.generation}` !== marchKey)
        throw new Error(`The native feed changed identity at render frame ${frameId}.`);
    nativeSession = sessionId;
    previousFrame = frameId;
    if (frameId >= witness.shoulder.frame && frameId <= resumed.frame) rows.set(frameId,
        { frame:frameId, step:b.physicsStep, feet:p.position, alive:p.alive, grounded:p.grounded,
          ram:s.march.feet, reason:s.march.holdReason, blocker:s.march.blockerOwner, gateOpen:b.gateOpenVerified });
}

const near = (a,b,slop) => a.length === 3 && b.length === 3 && a.every((v,i) => Math.abs(v-b[i])<=slop);
const at = mark => {
    const row = rows.get(mark.frame);
    if (!row || row.step !== mark.step || !row.alive || !row.grounded ||
        row.reason !== mark.reason || row.blocker !== mark.blocker ||
        !near(row.ram,mark.ram,.002) || !near(row.feet,mark.feet,.002))
        throw new Error(`Receipt mark ${mark.step} is not the observed live frame.`);
    return row;
};
const approach = at(witness.shoulder), first = at(hold.first), end = at(hold.last), recovered = at(resumed);
const paused = [...rows.values()].filter(r => r.frame >= first.frame && r.frame <= end.frame);
const presentAtCurtain = approach.feet[0]>8122.30 && approach.feet[0]<8122.85 &&
    approach.feet[2]<-2.85 && approach.feet[2]>-3.35 && near(approach.feet,first.feet,.005);
if (!presentAtCurtain || paused.length < 3 || end.step-first.step<36 || relief.from.frame !== end.frame ||
    paused.some(r => !r.grounded || !r.alive || r.gateOpen || r.reason !== 'ram_contact_unresolved' ||
        r.blocker !== actor || !near(r.ram,first.ram,.002) || !near(r.feet,first.feet,.002)) ||
    recovered.gateOpen || recovered.blocker===actor || recovered.ram[2]-end.ram[2]<=.15 ||
    recovered.feet[0]-end.feet[0]<.5 || recovered.step<=end.step)
    throw new Error('No same-state unresolved hold at the live curtain, followed by native recovery after relief.');

const stdout = read('stdout.log');
const blockers = [...stdout.matchAll(/\[CloudbreakRamBlocker\] id=(\d+:\d+) [^\n]+ player=1 grounded=1 [^\n]+ feet=\(([^)]+)\) cartZ=([^ ]+) reason=ram_contact_unresolved/g)]
    .filter(row => +row[1].split(':')[0]===actor && near(row[2].split(',').map(Number),first.feet,.006) && Math.abs(+row[3]-first.ram[2])<.002);
if (blockers.length !== 1) throw new Error('Missing live same-player blocker generation and contact pose.');
const actorKey = blockers[0][1];
const paidShoulder = [...stdout.matchAll(/\[CloudbreakRamPressure\] ram=(\d+:\d+) actor=(\d+:\d+) cartZ=(-?\d+\.\d+) next=(-?\d+\.\d+) displaced=\((-?\d+\.\d+),(-?\d+\.\d+)\) group=(\d+)/g)]
    .filter(r => r[1]===marchKey && r[2]===actorKey && +r[3]>=first.ram[2]-.002 && +r[4]<=recovered.ram[2]+.002 && +r[5]>.001 && Math.abs(+r[6])<.00005)
    .map(r => ({ fromZ:+r[3], toZ:+r[4], actorDeltaX:+r[5], groupSize:+r[7] }));
if (!paidShoulder.length) throw new Error('No committed lateral contact from the same ram to the same live player during recovery.');
console.log(JSON.stringify({ pid:receipt.pid, sha256:receipt.sha256, session:nativeSession, visit:receipt.visitId,
    actor:actorKey, ram:marchKey, ordinaryMovementInputs:4, approach, held:[first,end], nativeHeldSamples:paused.length,
    recovered, paidShoulder, scope:'ordinary_closed_run_jamb_hold_then_player_relief_and_committed_side_push',
    initialCandidateRejectedBySpecificSolidCertified:false, allDirectionsImpossibleCertified:false, dynamicSupportLossCertified:false }, null, 2));

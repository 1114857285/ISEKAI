import { createReadStream, existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { createInterface } from 'node:readline';

// Offline account of an existing ordinary-arena observation, not a launch or
// a replacement for player-visible shots, cleanup, or a full round result.
const dir = process.argv[2];
if (!dir) throw new Error('Usage: node Measure-CloudbreakWorkMarch.mjs <closed arena session path> [authored dock Z]');
const dockZ = Number(process.argv[3] ?? -4.10); // historical visits used -4.10 m
if (!Number.isFinite(dockZ)) throw new Error('Invalid authored dock Z');
const launch = JSON.parse(readFileSync(join(dir, 'arena-siege-auto.json'), 'utf8').replace(/^\uFEFF/, ''));
if (launch.scope !== 'visible_arena_siege_ai_diagnostic' || !(launch.visitId > 0))
    throw new Error('No admitted visible arena visit');

let first, last, maxRam, ramEntireTrip, ramFirstWinding, firstGate, previousStep = 0, nativeSession, roundId;
const deployed = [], completed = [], blocked = new Map(), maxAdvance = [0, 0, 0];
const sampledHoldReasons = Array.from({ length:3 }, () => Object.create(null));
const ramAimKeys = new Set();
let samples = 0, reversedSamples = 0;
const input = createInterface({ input: createReadStream(join(dir, 'runtime', 'snapshots.jsonl')), crlfDelay: Infinity });
for await (const line of input) {
    if (!line.includes('"layer":"CloudbreakCastleBattlefield"')) continue;
    const { sessionId, frameId, summary } = JSON.parse(line);
    const s = summary?.cloudbreakBattle;
    if (s?.phase !== 'fighting' || s.visitId !== launch.visitId) continue;
    if (!sessionId || (nativeSession && sessionId !== nativeSession) || s.side !== launch.side ||
        s.attackInitial !== 144 || s.defenseInitial !== 96 || s.physicsStep < previousStep)
        throw new Error(`Unexpected visit, roster, or step at frame ${frameId}`);
    nativeSession = sessionId;
    if (s.roundId !== undefined) {
        if (!(s.roundId > 0) || (roundId && roundId !== s.roundId)) throw new Error(`Unexpected round at frame ${frameId}`);
        roundId = s.roundId;
    }
    previousStep = s.physicsStep;
    const ram = s.stations[0];
    const ladders = s.ladders;
    if (!ram?.march || ram.march.feet?.length !== 3 || ladders.length !== 2) throw new Error('March observations unavailable');
    const devices = [`${ram.device.id}:${ram.device.generation}`, ...ladders.map(l => `${l.deviceId}:${l.deviceGeneration}`)];
    const progress = [ram.march.advance, ...ladders.map(l => l.advance)];
    const row = { frame: frameId, step: s.physicsStep, ramFeet: ram.march.feet, progress,
        gateOpen: s.gateOpenVerified, ramWinding: ram.winding, gateAim: ram.aimTarget,
        raise: ladders.map(l => l.raise), owners: [ram.march.blockerOwner, ...ladders.map(l => l.blockerOwner)],
        holds: [ram.march.holdReason, ...ladders.map(l => l.holdReason)] };
    for (let i = 0; i < devices.length; ++i) {
        if (!Number.isFinite(progress[i]) || progress[i] < 0 || progress[i] > 1) throw new Error(`Invalid advance at ${frameId}`);
        if (deployed[i] && deployed[i] !== devices[i]) throw new Error(`Changed equipment generation at ${frameId}`);
        deployed[i] = devices[i];
        if (last && progress[i] + .00002 < last.progress[i]) ++reversedSamples;
        maxAdvance[i] = Math.max(maxAdvance[i], progress[i]);
        if (i && row.raise[i - 1] >= 1 && !completed[i - 1]) completed[i - 1] = row;
        const hold = row.holds[i];
        if (hold) sampledHoldReasons[i][hold] = (sampledHoldReasons[i][hold] ?? 0) + 1;
        if (row.owners[i]) {
            const key = `${i}:${row.owners[i]}`;
            const entry = blocked.get(key) ?? { count: 0, first: row.step };
            ++entry.count;
            entry.last = row.step;
            blocked.set(key, entry);
        }
    }
    if (!maxRam || progress[0] > maxRam.progress[0]) maxRam = row;
    if (!ramEntireTrip && Math.abs(ram.march.feet[2] - dockZ) <= .003 && progress[0] > .9999) ramEntireTrip = row;
    if (!ramFirstWinding && ram.winding) ramFirstWinding = row;
    if (row.gateAim?.id > 0 && row.gateAim?.generation > 0) ramAimKeys.add(`${row.gateAim.id}:${row.gateAim.generation}`);
    if (!firstGate && row.gateOpen) firstGate = row;
    first ??= row;
    last = row;
    ++samples;
}
if (!first || first.progress.some(x => x > .05)) throw new Error('No fresh camp position observed');
const impactPattern = /\[CloudbreakRamImpact\] round=(\d+) ram=(\d+:\d+) crew=(\d+:\d+) gate=(\d+:\d+) stroke=(\d+) damage=(\d+\.\d+) destroyed=([01]) z=(-?\d+\.\d+)/g;
const impacts = [];
const nativeLog = readFileSync(join(dir, 'stdout.log'), 'utf8');
const boundaryRows = [...nativeLog.matchAll(/\[CloudbreakRamBoundary\] visit=(\d+) step=(\d+) ram=(\d+:\d+) parkedZ=(-?\d+\.\d+) mode=readonly campSupported=([01]) wallHit=([01]) wallOwner=(\d+) curtainOwner=(\d+) sameWall=([01]) fraction=(\d+\.\d+)/g)];
let boundaryQuery = null;
if (boundaryRows.length) {
    if (boundaryRows.length !== 1 || !existsSync(join(dir,'field-monitor.closed')) || existsSync(join(dir,'field-monitor.failed')))
        throw new Error('Ram boundary report needs a single witness in a normally closed visible run.');
    const [, visit, step, ram, feetZ, camp, wallHit, wallOwner, curtainOwner, sameWall, fraction] = boundaryRows[0];
    const admission = [...nativeLog.matchAll(/\[CloudbreakVisit\] fighting=(\d+) step=(\d+) attack=144 defense=96\b/g)]
        .filter(m => +m[1] === launch.visitId);
    // A fixed-step witness can precede the 5 Hz snapshots. Bind it to the
    // actual engagement at the camp; then check the subsequent snapshot can
    // be reached by the authored capped per-step motor, not by relocation.
    const subsequentAdvance = first.ramFeet[2] - +feetZ;
    if (+visit !== launch.visitId || ram !== deployed[0] || admission.length !== 1 || +step !== +admission[0][2]+1 ||
        +step > first.step || Math.abs(+feetZ + 55.10) > .01 || subsequentAdvance < -.003 ||
        subsequentAdvance > (first.step - +step)*1.30*.10+.003)
        throw new Error('Boundary query does not match the real camp vehicle in this visit.');
    const samples = [...nativeLog.matchAll(/\[CloudbreakRamEdge\] visit=(\d+) step=(\d+) sample=(\d+) inside=([01]) authorAllows=([01]) nativeSupported=([01]) hit=([01]) owner=(\d+) z=(-?\d+\.\d+)/g)]
        .map(([, v, s, index, inside, allows, supported, hit, owner,z]) => ({ visit:+v, step:+s, index:+index,
            inside:inside==='1', allows:allows==='1', supported:supported==='1', hit:hit==='1', owner, z:+z }));
    if (samples.length !== 7 || samples.some((s,i) => s.visit !== +visit || s.step !== +step || s.index !== i))
        throw new Error('Incomplete or mismatched native wheel support samples.');
    const owner = String(0x434c4442524b3031n);
    const edgeExpected = samples.every(s => {
        const hasGround = [1,3,5,6].includes(s.index);
        return !s.allows && s.inside === hasGround && s.supported === hasGround && (s.owner === owner) === hasGround;
    });
    boundaryQuery = { scope:'read_only_live_world_candidate_queries', campSupported:camp==='1',
        oldDockRejectedByRealCurtain:wallHit==='1' && sameWall==='1' && wallOwner===curtainOwner && wallOwner!=='0',
        nativeWallOwner:wallOwner, independentCurtainOwner:curtainOwner, wallFraction:+fraction,
        edgeExpected, samples, movedCartOrCharacterForCase:false, dynamicPinchOrLossOfSupportCertified:false };
}
for (const [, round, ram, crew, gate, stroke, damage, destroyed, z] of nativeLog.matchAll(impactPattern)) {
    if (Number(round) !== roundId || ram !== deployed[0] || !ramEntireTrip || Math.abs(Number(z) - dockZ) > .003 ||
        ram === gate || ram === crew || gate === crew || !(Number(stroke) > (impacts.at(-1)?.stroke ?? 0)) || !(Number(damage) > 0))
        throw new Error(`Invalid or unmatched native ram impact for stroke ${stroke}`);
    impacts.push({ round: Number(round), ram, crew, gate, stroke: Number(stroke), damage: Number(damage), destroyed: destroyed === '1',
        sampledAim: ramAimKeys.has(gate), z: Number(z) });
}
const berthPattern = /\[CloudbreakRamBerth\] step=(\d+) actor=(\d+:\d+) reason=(\w+) owner=(\d+) feet=\((-?\d+\.\d+),(-?\d+\.\d+)\) berth=\((-?\d+\.\d+),(-?\d+\.\d+)\)/g;
const firstBerthRejections = Array.from(nativeLog.matchAll(berthPattern), ([, step, actor, reason, owner, footX, footZ, goalX, goalZ]) =>
    ({ step: Number(step), actor, reason, owner, feet: [Number(footX), Number(footZ)], berth: [Number(goalX), Number(goalZ)] }));
const pressurePattern = /\[CloudbreakRamPressure\] ram=(\d+:\d+) actor=(\d+:\d+) cartZ=(-?\d+\.\d+) next=(-?\d+\.\d+) displaced=\((-?\d+\.\d+),(-?\d+\.\d+)\)(?: group=(\d+))?/g;
const pressureMoves = Array.from(nativeLog.matchAll(pressurePattern), ([, ram, actor, fromZ, nextZ, dx, dz, group]) => {
    if (ram !== deployed[0] || !(Number(nextZ) > Number(fromZ)) || Math.hypot(Number(dx),Number(dz)) < .001)
        throw new Error('Invalid native ram contact displacement');
    return { ram, actor, fromZ: Number(fromZ), nextZ: Number(nextZ), delta: [Number(dx), Number(dz)], group: group === undefined ? null : Number(group) };
});
const pressureSteps = new Map();
for (const row of pressureMoves) {
    if (row.group === null) continue; // old builds did not publish a group size
    const key = `${row.ram}/${row.fromZ}/${row.nextZ}`;
    let step = pressureSteps.get(key);
    if (!step) pressureSteps.set(key, step = { ram: row.ram, fromZ: row.fromZ, nextZ: row.nextZ, group: row.group, actors: [] });
    if (row.group < 1 || step.group !== row.group || step.actors.includes(row.actor) || step.actors.length >= step.group)
        throw new Error(`Invalid group witness for ram ${key}`);
    step.actors.push(row.actor);
}
const pressureGroupSteps = Array.from(pressureSteps.values()).filter(step => step.group > 1)
    .map(step => ({ ...step, allActorsLogged: step.actors.length === step.group }));
const verifiedPressureGroups = pressureGroupSteps.filter(step => step.allActorsLogged);
const playerContactObserved = Boolean(launch.ramContactProbe && pressureMoves.some(row => Number(row.actor.split(':')[0]) === launch.ramContactProbe.actor));
console.log(JSON.stringify({ pid: launch.pid, sha256: launch.sha256, side: launch.side, visit: launch.visitId, status: launch.status,
    devices: deployed, samples, first, last, maxAdvance, maxRam, ramEntireTrip, ramFirstWinding, firstGate, dockZ,
    laddersRaised: [completed[0] ?? null, completed[1] ?? null], reversedSamples, firstBerthRejections,
    blockers: Object.fromEntries(blocked), sampledHoldReasons, lastFightingLadders: launch.lastFightingLadders, impacts, pressureMoves, pressureGroupSteps, verifiedPressureGroups, playerContactObserved,
    ramDestroyedGate: Boolean(firstGate && impacts.some(x => x.destroyed)), boundaryQuery,
    notice: 'Gate-open observation by itself does not attribute damage to the ram.' }, null, 2));

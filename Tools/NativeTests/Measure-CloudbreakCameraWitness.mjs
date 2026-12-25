import { createHash } from 'node:crypto';
import { createReadStream, readFileSync } from 'node:fs';
import { basename, join } from 'node:path';
import { createInterface } from 'node:readline';

const [root, ...images] = process.argv.slice(2);
if (!root || images.length === 0 || images.some(name => basename(name) !== name || !name.endsWith('.png'))) {
    throw new Error('Usage: node Measure-CloudbreakCameraWitness.mjs <owned session> <capture.png> [...]');
}
const launch = JSON.parse(readFileSync(join(root, 'arena-siege-auto.json'), 'utf8').replace(/^\uFEFF/, ''));
const highridgeWard = launch.side === 'defenders' && launch.mapMounted === 'highridge-castle' &&
    ['east','west','rear'].includes(launch.highridgeWalk?.wing) &&
    launch.highridgeWalk.visit === launch.visitId;
if ((launch.side !== 'attackers' && !highridgeWard) || !launch.visitId || !launch.pid || !/^[\da-f]{64}$/i.test(launch.sha256 ?? '')) {
    throw new Error('No bound ordinary attack-side or Highridge ward arena run');
}
const samples = [];
const stream = createReadStream(join(root, 'runtime', 'snapshots.jsonl'), { encoding: 'utf8' });
for await (const line of createInterface({ input: stream, crlfDelay: Infinity })) {
    if (!line.trim()) continue;
    const row = JSON.parse(line.replace(/^\uFEFF/, ''));
    const battle = row.summary?.cloudbreakBattle;
    if (battle?.visitId !== launch.visitId || battle.phase !== 'fighting' || !battle.cameraWitness) continue;
    samples.push({ frame: row.frameId, step: battle.physicsStep,
        feet: row.summary.player?.position, velocity: row.summary.player?.velocity, grounded: row.summary.player?.grounded,
        camera: battle.cameraWitness });
}
const trace = /\[CloudbreakCameraDraw\] frame=(\d+) request=([\w-]+) visit=(\d+) ndc=\(([-\d.]+),([-\d.]+)\) batches=(\d+) instances=(\d+) player=(\d+) actor=(\d+):(\d+) part=(\d+) kind=(\d+) nearRayM=([-\d.]+)/g;
const blendTrace = /\[CloudbreakCameraBlend\] frame=(\d+) request=([\w-]+) visit=(\d+) queued=(\d+) recorded=(\d+)(?: followedQueued=(\d+) followedRecorded=(\d+))?/g;
const nativeLog = readFileSync(join(root, 'stdout.log'), 'utf8');
const draws = Array.from(nativeLog.matchAll(trace),
    ([, frame, requestId, visit, x, y, batches, instances, player, actor, generation, part, kind, m]) => ({
        frame: Number(frame), requestId, visit: Number(visit), ndc: [Number(x), Number(y)], batches: Number(batches),
        instances: Number(instances), player: Number(player), actor: Number(actor), generation: Number(generation) || null,
        part: Number(part), kind: Number(kind), nearRayM: Number(m),
    }));
const blend = Array.from(nativeLog.matchAll(blendTrace), ([, frame, requestId, visit, queued, recorded, followedQueued, followedRecorded]) => ({
    frame: Number(frame), requestId, visit: Number(visit), queued: Number(queued), recorded: Number(recorded),
    followedQueued: followedQueued === undefined ? null : Number(followedQueued),
    followedRecorded: followedRecorded === undefined ? null : Number(followedRecorded),
}));
const captures = images.map(image => {
    const receipt = JSON.parse(readFileSync(join(root, `${image}.capture.json`), 'utf8').replace(/^\uFEFF/, ''));
    const source = receipt.payload?.outputJson;
    const sha256 = createHash('sha256').update(readFileSync(join(root, image))).digest('hex');
    if (!receipt.ok || !source?.fullSourceFrameCovered || !source?.gameUiPassSubmitted ||
        source.captureLayer !== 'player_presentation' || sha256 !== source.imageSha256?.toLowerCase() || !source.captureFrameId ||
        source.requestId !== receipt.payload.requestId || receipt.payload.projectRuntimeMutated !== false) {
        throw new Error(`Mismatched player presentation or capture provenance: ${image}`);
    }
    const before = samples.findLast(row => row.frame <= source.captureFrameId);
    const after = samples.find(row => row.frame >= source.captureFrameId);
    const sameCapture = draw => draw.requestId === source.requestId && draw.frame === source.captureFrameId && draw.visit === launch.visitId;
    const hits = draws.filter(sameCapture);
    if (hits.length !== 0 && (hits.length !== 5 || new Set(hits.map(x => x.ndc.join(','))).size !== 5 ||
        hits.some(x => x.batches !== hits[0].batches || x.instances !== hits[0].instances ||
            (x.actor ? !(x.nearRayM >= 0 && x.nearRayM <= 2.5) : x.nearRayM !== -1)))) {
        throw new Error(`Incomplete/malformed draw witness: ${image}`);
    }
    const nearBlend = blend.filter(sameCapture);
    if (nearBlend.length > 1 || nearBlend.some(row => row.recorded > row.queued || (row.followedQueued !== null &&
        (row.followedQueued > row.queued || row.followedRecorded > row.recorded || row.followedRecorded > row.followedQueued)))) {
        throw new Error(`Malformed camera near blend witness: ${image}`);
    }
    return { image, requestId: source.requestId, frame: source.captureFrameId, sha256,
        source: [source.sourceFrameWidth, source.sourceFrameHeight], exported: [source.captureWidth, source.captureHeight],
        before: before ?? null, after: after ?? null, submittedPrimitiveHits: hits.length ? hits : null,
        nearBlend: nearBlend[0] ?? null };
});
console.log(JSON.stringify({ scope: 'ordinary_visible_camera_diagnostic', launch, captures,
    limit: 'A CPU triangle hit identifies only a submitted direct primitive. A blend callback witnesses command recording, not GPU pixel ownership or output.' }, null, 2));

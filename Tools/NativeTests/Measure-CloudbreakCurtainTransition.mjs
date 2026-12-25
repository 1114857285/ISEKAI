// Reconcile two already captured scene-color frames with the physical west
// opening in the same ordinary, closed arena visit. No game inputs or launch.
import { createReadStream, existsSync, readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { basename, join, resolve } from 'node:path';
import { createInterface } from 'node:readline';

const [, , dir, intactFile, openedFile] = process.argv;
const require = (ok, why) => { if (!ok) throw new Error(why); };
const read = file => readFileSync(join(dir,file),'utf8').replace(/^\uFEFF/,'');
const json = file => JSON.parse(read(file));
require(dir && intactFile && openedFile && intactFile !== openedFile &&
    [intactFile,openedFile].every(f => f === basename(f) && /^scene-color-\d+\.png$/.test(f)),
    'Usage: node Measure-CloudbreakCurtainTransition.mjs <closed session> <intact scene-color PNG basename> <open scene-color PNG basename>');
require(existsSync(join(dir,'field-monitor.closed')) && !existsSync(join(dir,'field-monitor.failed')),
    'The owned visible monitor must have closed normally.');
const run = json('arena-siege-auto.json');
const inspection = json('inspection.json');
require(['observation_window_complete','settlement_observed'].includes(run.status) && run.pid === inspection.pid &&
    run.visitId > 0 && run.rosters.initial.join('/') === '144/96' && /^[0-9A-Fa-f]{64}$/.test(run.sha256),
    'Not a verified ordinary arena launch.');
require(read('field-monitor.closed').trim().split(/\s+/)[0] === String(run.pid), 'Visible monitor was not bound to this game PID.');

const imgs = [intactFile,openedFile].map(file => {
    const receipt = json(file+'.capture.json');
    const src = receipt.payload?.outputJson;
    const sha = createHash('sha256').update(readFileSync(join(dir,file))).digest('hex');
    require(receipt.ok && receipt.accessLevel === 'ReadOnly' && receipt.payload?.status === 'Completed' &&
        resolve(receipt.bridgeDirectory).toLowerCase() === resolve(dir,'bridge').toLowerCase() &&
        src?.requestedPurposeSatisfied && src?.captureLayer === 'scene_color' &&
        src.evidencePurpose === 'visual_attribution' && !src.containsGameUi && !src.containsDeveloperUi &&
        !src.productionContentMutated && src.fullSourceFrameCovered && src.aspectFitPreserved && src.upperLeftCropRejected &&
        Number.isSafeInteger(src.captureFrameId) && src.captureFrameId > 0 && sha === src.imageSha256.toLowerCase(),
        'Capture is not bound to a checked source image and this Bridge directory: '+file);
    return { file, frame:src.captureFrameId, sha, source:[src.sourceFrameWidth,src.sourceFrameHeight],
        size:[src.captureWidth,src.captureHeight], before:null, after:null };
});
require(imgs[0].frame < imgs[1].frame, 'Capture order must be intact then open.');

const log = read('stdout.log');
const opened = [...log.matchAll(/^\[CloudbreakVisit\] masonry_route_open step=(\d+)\s*$/gm)];
require(opened.length===1 && ['cloudbreak_curtain_masonry.glb','cloudbreak_curtain_breach_intact.glb'].every(file =>
    log.split(/\r?\n/).some(line => line.startsWith(`[CloudbreakEntryLoad] round=${run.visitId} `) && line.endsWith(file+' state=ready'))),
    'Could not bind both wall assets and one native opening to this visit.');
const openStep = Number(opened[0][1]);

let session = null, seen = 0, firstBreachOrders = null, firstBreachHandoffs = null;
for await (const line of createInterface({input:createReadStream(join(dir,'runtime/snapshots.jsonl')),crlfDelay:Infinity})) {
    if (!line.trim()) continue;
    const s = JSON.parse(line.replace(/^\uFEFF/,''));
    const b = s.summary?.cloudbreakBattle;
    if (b?.visitId!==run.visitId || b.roundId!==run.visitId || b.phase!=='fighting') continue;
    require(s.sessionId && (!session || s.sessionId===session), 'Ordinary capture and native visit changed sessions.');
    session=s.sessionId; ++seen;
    const n = { frame:s.frameId, step:b.physicsStep, breach:b.westBreachOpen, gate:b.gateOpenVerified,
        player:s.summary.player?.entity, feet:s.summary.player?.position, grounded:s.summary.player?.grounded,
        probe:b.westWallProbe };
    for (const img of imgs) {
        if (s.frameId<=img.frame && (!img.before || s.frameId>img.before.frame)) img.before=n;
        if (s.frameId>=img.frame && (!img.after || s.frameId<img.after.frame)) img.after=n;
    }
    if (b.westBreachOpen) {
        if (!firstBreachOrders && b.frontline?.entryOrders?.breach>0)
            firstBreachOrders={step:b.physicsStep,count:b.frontline.entryOrders.breach,gate:b.gateOpenVerified};
        if (!firstBreachHandoffs && b.frontline?.entryMeleeHandoffs?.breach>0)
            firstBreachHandoffs={step:b.physicsStep,count:b.frontline.entryMeleeHandoffs.breach,gate:b.gateOpenVerified};
    }
}
for (const [i,img] of imgs.entries()) {
    require(img.before && img.after && img.frame-img.before.frame<=12 && img.after.frame-img.frame<=12,
        'No fresh native bracket for '+img.file);
    require([img.before,img.after].every(n => n.breach===!!i && n.gate===false && n.probe?.probes>0 &&
        n.probe.passed===n.probe.probes && !n.probe.firstFailure &&
        (i ? n.step>=openStep && n.probe.step===openStep : n.step<openStep)),
        'No same-state physical bracket for '+img.file);
}
console.log(JSON.stringify({status:'native_curtain_transition_diagnostic',pid:run.pid,sha256:run.sha256,visitId:run.visitId,
    side:run.side,session,seen,openStep,images:imgs,firstBreachOrders,firstBreachHandoffs,
    limits:'Native brackets bind state and source; images still need visual inspection. Orders and melee handoffs are not a player route or individual traversal trajectories.'},null,2));

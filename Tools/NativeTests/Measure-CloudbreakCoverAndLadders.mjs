// Read an already closed, visible ordinary arena run. Report observed events,
// never infer a blocked shot from a ground/geometry ray or a lack of damage.
import { readFileSync, existsSync, createReadStream } from "node:fs";
import { join, basename } from "node:path";
import { createHash } from "node:crypto";
import { createInterface } from "node:readline";
import { readSortieCohorts } from "./CloudbreakSortieCohorts.mjs";
import { WallSupplyTrace } from "./CloudbreakWallSupplyTrace.mjs";

const dir = process.argv[2];
if (!dir || !existsSync(join(dir, "field-monitor.closed")) ||
    existsSync(join(dir, "field-monitor.failed"))) {
    throw new Error("Use the directory of a normally closed visible arena run.");
}
const load = name => readFileSync(join(dir, name), "utf8").replace(/^\uFEFF/, "");
const launch = JSON.parse(load("arena-siege-auto.json"));
const recap = launch.recap;
const remaining = launch.rosters?.remaining;
// Recap stabilization is a more specific terminal state of the same ordinary
// diagnostic. Require the held result; a renamed timeout must still fail.
const heldNaturalRecap = launch.status === "recap_held_without_confirmation" && launch.lastPhase === "settlement" &&
    Number.isSafeInteger(recap?.freshFrames) && recap.freshFrames >= 8 && recap.observedSeconds >= 6 &&
    recap.firstFrame < recap.lastFrame && recap.choice === 0 && recap.canRematch === true &&
    Array.isArray(recap.assetConditions) && recap.assetConditions.length === 7 && Array.isArray(remaining) && remaining.length === 2 &&
    (recap.outcome === 2 && remaining[0] > 0 && remaining[1] === 0 || recap.outcome === 3 && remaining[0] === 0 && remaining[1] > 0);
if (!(["observation_window_complete", "settlement_observed"].includes(launch.status) || heldNaturalRecap) ||
    launch.rosters?.initial?.join("/") !== "144/96" || !launch.visitId || !launch.sha256) {
    throw new Error("Run did not verify ordinary 144/96 combat and its visit identity.");
}
const visit = String(launch.visitId);
const lanes = Array.from({ length: 2 }, () => ({
    openStep: null, firstAscendedStep: null, ascended: 0, interruptions: {},
    firstBlockByOwner: {}, blockerTrace: [],
}));
const boards = Array.from({ length: 2 }, () => ({ impacts: [], exposedDamage: [] }));
const supply = Array.from({ length: 2 }, () => ({ collection: [], returnFire: [], startingStock: null, lastStock: null,
    minimumStock: null, firstEmptyStep: null, emptyDemand: null }));
const supplySampledStocks = [new Set(), new Set()];
const supplyEmptyWitnesses = [[], []];
const supplyTrace = [new WallSupplyTrace(), new WallSupplyTrace()];
const arrowReview = launch.arrowSupplyReview;
const arrowReviews = (arrowReview?.captured ?? []).map(at => ({ at,
    capture: loadPlayerCapture(at.capture, at.frame, launch.wallView?.status), anchor: null, near: [] }));
const counterpush = { openFrontWithGlobalAdvantageSamples: 0, firstGlobalSample: null,
    lastGlobalSample: null, largestOutsideDefenderCount: 0, transitions: [],
    guardAssembly: [], sortieCohorts: [], tightPostSamples: 0, withoutTripletInTightPosts: 0, maxTightPostGuards: [null, null],
    eligibility: { knownSamples: 0, firstVerifiedOpeningStep: null, firstStrengthStep: null,
        bothOpenAndStrong: 0, thenBlockedByThreatAtHome: 0, thenBlockedByGarrison: 0 } };
const routeProbe = launch.fieldCoverProbe;
const routeSamples = [];
const wallView = launch.wallView;
const wallViewRows = new Map();
const wallViewFrameBounds = [];
const wallContrast = wallView?.contrast;
const wallContrastRows = new Map();
const wallIds = bodies => bodies?.map(a => `${a.id}:${a.generation}`).sort() ?? [];
function loadPlayerCapture(path, earliestFrame, status) {
    if (!path) return null;
    const name = basename(path);
    const capture = JSON.parse(load(name + ".capture.json"));
    const wallCapture = capture.payload?.outputJson;
    const sha = createHash("sha256").update(readFileSync(join(dir, name))).digest("hex");
    if (status !== "player_camera_captured" || !capture.ok || !wallCapture?.fullSourceFrameCovered ||
        !wallCapture.aspectFitPreserved || !wallCapture.upperLeftCropRejected || !wallCapture.requestedPurposeSatisfied || wallCapture.captureLayer !== "player_presentation" ||
        !wallCapture.containsGameUi || !wallCapture.gameUiPassSubmitted || sha !== wallCapture.imageSha256?.toLowerCase() ||
        wallCapture.captureFrameId < earliestFrame) throw new Error("Invalid wall-view source layer or capture identity.");
    return { frame: wallCapture.captureFrameId, name, sha256: sha,
        source: [wallCapture.sourceFrameWidth, wallCapture.sourceFrameHeight], size: [wallCapture.captureWidth, wallCapture.captureHeight] };
}
const wallCapture = loadPlayerCapture(wallView?.capture, wallView?.last?.frame, wallView?.status);
const wallAfterCapture = loadPlayerCapture(wallContrast?.second?.capture, wallContrast?.second?.frame, wallView?.status);
const screenArt = launch.fieldScreenReview;
const screenCapture = loadPlayerCapture(screenArt?.capture, screenArt?.at?.frame, screenArt?.status);
let screenArtAnchor = null;
const screenArtFrames = [];
const flightProbe = launch.fieldScreenIntercept;
const flightWing = flightProbe?.screen ?? 0;
const flightSign = flightWing === 1 ? -1 : 1;
const flightSite = flightWing === 1 ? 'East' : 'West';
let flightFrame = null;
let firstFlightDeparture = null;
if (flightProbe && (![0,1].includes(flightWing) || (flightProbe.sidestepSign != null && flightProbe.sidestepSign !== flightSign))) {
    throw new Error('Field screen identity or direction is invalid.');
}
let samples = 0;
let priorStep = -1;
const path = join(dir, "runtime", "snapshots.jsonl");
for await (const line of createInterface({ input: createReadStream(path), crlfDelay: Infinity })) {
    if (!line.trim()) continue;
    const snapshot = JSON.parse(line.replace(/^\uFEFF/, ""));
    const battle = snapshot.summary?.cloudbreakBattle;
    if (!battle || String(battle.visitId) !== visit || battle.phase !== "fighting" ||
        String(battle.roundId) !== visit || !Array.isArray(battle.ladders)) continue;
    const step = battle.physicsStep;
    if (screenCapture && snapshot.sessionId === screenArt.at.session &&
        (snapshot.frameId === screenArt.at.frame || Math.abs(snapshot.frameId-screenCapture.frame) <= 12)) {
        const p = snapshot.summary.player;
        const site = battle.fieldScreenSites?.find(s => s.key === screenArt.site && s.screen === (screenArt.wing === "west" ? 0 : 1));
        if (site && p?.entity === screenArt.actor && p.alive && p.grounded && site.x === screenArt.board[0] && site.z === screenArt.board[1]) {
            const row = { frame: snapshot.frameId, step, site, feet: p.position };
            if (snapshot.frameId === screenArt.at.frame && step === screenArt.at.step && p.position.every((v,i) => v === screenArt.at.feet[i])) {
                screenArtAnchor = row;
            }
            if (Math.abs(row.frame-screenCapture.frame) <= 12 && p.velocity?.every(v => Math.abs(v) < .10) &&
                p.position.every((v,i) => Math.abs(v-screenArt.at.feet[i]) < .08)) screenArtFrames.push(row);
        }
    }
    if (wallView && snapshot.sessionId === wallView.nativeSession) {
        const p = snapshot.summary.player;
        if (wallView.actor === p?.entity && p.alive && p.grounded) {
            const row = { frame: snapshot.frameId, step, feet: p.position };
            if (wallView.legs.some(leg => leg.reached?.frame === row.frame)) wallViewRows.set(row.frame, row);
            // Native snapshots need not be exported on the exact render frame.
            if ((wallCapture && Math.abs(row.frame - wallCapture.frame) <= 12 ||
                wallAfterCapture && Math.abs(row.frame - wallAfterCapture.frame) <= 12) &&
                p.velocity?.every(v => Math.abs(v) < .10)) wallViewFrameBounds.push({...row, witness: battle.wallViewWitness});
            if (wallContrast && (row.frame === wallView.last.frame || row.frame === wallContrast.second?.frame)) {
                wallContrastRows.set(row.frame, {...row, witness: battle.wallViewWitness});
            }
        }
    }
    if (flightProbe?.launch && snapshot.frameId === flightProbe.launch.frame && step === flightProbe.launch.step &&
        snapshot.summary.player?.entity === flightProbe.actor && snapshot.summary.player.alive && snapshot.summary.player.grounded) {
        flightFrame = { frame:snapshot.frameId, step, shot:battle.fieldScreenFlight, feet:snapshot.summary.player.position };
    }
    if (flightFrame && !firstFlightDeparture && step > flightFrame.step && step<=flightFrame.step+142) {
        const p=snapshot.summary.player;
        if (p?.entity===flightProbe.actor && p.alive && p.grounded && (p.position[0]-flightFrame.feet[0])*flightSign>.60) {
            firstFlightDeparture={frame:snapshot.frameId,step,feet:p.position};
        }
    }
    if (!Number.isSafeInteger(step) || step <= priorStep) continue;
    priorStep = step;
    ++samples;
    if (routeProbe?.status === "sheltered" && step >= routeProbe.step && step <= routeProbe.shelterObserved?.step) {
        const player = snapshot.summary.player;
        if (player?.entity === routeProbe.actor && player.position?.length === 3 && player.position.every(Number.isFinite)) {
            routeSamples.push({ step, frame: snapshot.frameId, feet: player.position,
                grounded: player.grounded === true, alive: player.alive === true });
        }
    }
    battle.ladders.forEach((ladder, wing) => {
        const lane = lanes[wing];
        if (!lane) throw new Error("Unexpected ladder.");
        if (ladder.phase === 4) lane.openStep ??= step;
        if (ladder.phase === 1 && ladder.holdReason === "ladder_advance_blocked" && ladder.blockerOwner) {
            const key = String(ladder.blockerOwner);
            const count = lane.firstBlockByOwner[key] ??= { first: step, last: step, samples: 0 };
            count.last = step;
            ++count.samples;
        }
        if (ladder.traversal?.ascended > 0) lane.firstAscendedStep ??= step;
        lane.ascended = ladder.traversal?.ascended ?? 0;
        lane.interruptions = ladder.traversal?.interruptionsByPhase ?? {};
    });
    battle.wallArrowSupply?.forEach((site, w) => {
        const state = supply[w];
        state.startingStock ??= site.stock;
        if (!Number.isSafeInteger(site.stock) || site.stock < 0 ||
            state.lastStock != null && site.stock > state.lastStock) throw new Error("Reserve stock changed invalidly in the current visit.");
        state.lastStock = site.stock;
        state.minimumStock = Math.min(state.minimumStock ?? site.stock, site.stock);
        supplySampledStocks[w].add(site.stock);
        if (site.stock === 0) state.firstEmptyStep ??= step;
    });
    if (arrowReview) for (const capture of arrowReviews) {
        const at = capture.at;
        const reading = battle.wallArrowInspection;
        const player = snapshot.summary.player;
        if (snapshot.sessionId !== at.session || reading?.wing !== arrowReview.wing || reading.stock !== at.stock ||
            battle.wallArrowSupply?.[arrowReview.wing]?.stock !== at.stock || player?.entity !== launch.wallView.actor ||
            !player.alive || !player.grounded || !player.position.every((v,i) => Math.abs(v-at.feet[i]) < .08)) continue;
        const row = { frame: snapshot.frameId, step, feet: player.position };
        if (row.frame === at.frame && row.step === at.step) capture.anchor = row;
        if (Math.abs(row.frame-capture.capture.frame) <= 12 && player.velocity?.every(v => Math.abs(v) < .10)) capture.near.push(row);
    }
    const front = battle.frontline;
    if (front) {
        counterpush.largestOutsideDefenderCount = Math.max(counterpush.largestOutsideDefenderCount,
            front.outsideDefenders ?? 0);
        // Necessary global prerequisites only. Tight post telemetry counts
        // actual 0.45m post arrival, not the sortie's 1.05m eligibility region.
        // Local clearance, eligible reserves and hold timing remain unknown.
        const known = [battle.attackRemaining, battle.defenseRemaining, front.outsideAttackers, front.wallAttackers,
            front.courtAttackers, front.transitingAttackers, front.wallDefenders, front.courtDefenders]
            .every(n => Number.isSafeInteger(n) && n >= 0) &&
            [battle.gateOpenVerified,battle.westBreachOpen].every(v => typeof v === 'boolean');
        const opening = battle.gateOpenVerified || battle.westBreachOpen;
        const strong = battle.attackRemaining > 0 && battle.defenseRemaining >= 20 &&
            battle.defenseRemaining * 5 >= battle.attackRemaining * 8;
        const clearHome = front.outsideAttackers === battle.attackRemaining &&
            !front.wallAttackers && !front.courtAttackers && !front.transitingAttackers;
        const enoughAtHome = front.wallDefenders >= 2 && front.courtDefenders + front.wallDefenders >= 16;
        if (known) {
            const stats = counterpush.eligibility;
            ++stats.knownSamples;
            if (opening) stats.firstVerifiedOpeningStep ??= step;
            if (strong) stats.firstStrengthStep ??= step;
            if (opening && strong) {
                ++stats.bothOpenAndStrong;
                if (!clearHome) ++stats.thenBlockedByThreatAtHome;
                else if (!enoughAtHome) ++stats.thenBlockedByGarrison;
            }
        }
        if (known && opening && strong && clearHome && enoughAtHome) {
            const fact = { step, attackRemaining: battle.attackRemaining, defenseRemaining: battle.defenseRemaining,
                outside: front.outsideAttackers, wallGuard: front.wallDefenders, courtGuard: front.courtDefenders };
            const court = battle.courtDefense;
            const posts = ['gate','westBreach'].map(name => court?.find(side => side.front === name)?.guardsAtPost);
            if (posts.every(n => Number.isSafeInteger(n) && n >= 0)) {
                fact.tightPostGuards = posts;
                ++counterpush.tightPostSamples;
                posts.forEach((n,i) => counterpush.maxTightPostGuards[i] = Math.max(n,counterpush.maxTightPostGuards[i] ?? n));
                if (!(battle.gateOpenVerified && posts[0] >= 3 || battle.westBreachOpen && posts[1] >= 3))
                    ++counterpush.withoutTripletInTightPosts;
            }
            ++counterpush.openFrontWithGlobalAdvantageSamples;
            counterpush.firstGlobalSample ??= fact;
            counterpush.lastGlobalSample = fact;
        }
    }
}
if (!samples) throw new Error("No same-visit gameplay snapshots.");

const log = load("stdout.log");
for (const m of log.matchAll(/\[CloudbreakScreenArrow\] visit=(\d+) step=(\d+) screen=([01]) panel=(\d+:\d+) part=(\S+) arrow=(\d+) shooter=(\d+:\d+) previous=(\([^)]+\)) hit=(\([^)]+\)) travel=([\d.]+) contact=([\d.]+)/g)) {
    if (m[1] !== visit) continue;
    if (Number(m[11]) > Number(m[10]) + 0.000001) throw new Error("Contact outside the actual travel segment.");
    boards[+m[3]].impacts.push({ step: +m[2], panel: m[4], part: m[5], arrow: m[6],
        shooter: m[7], previous: m[8], hit: m[9], travelMeters: +m[10], contactMeters: +m[11] });
}
for (const m of log.matchAll(/\[CloudbreakScreenExposedHit\] visit=(\d+) step=(\d+) screen=([01]) arrow=(\d+) shooter=(\d+:\d+) actor=(\d+:\d+) feet=(\([^)]+\)) hit=(\([^)]+\)) hp=([\d.]+)->([\d.]+)/g)) {
    if (m[1] !== visit) continue;
    if (+m[10] >= +m[9]) throw new Error("Exposed-arrow witness without health loss.");
    boards[+m[3]].exposedDamage.push({ step: +m[2], arrow: m[4], shooter: m[5], actor: m[6], feet: m[7],
        hit: m[8], hpBefore: +m[9], hpAfter: +m[10] });
}
const allSolidArrows = new Set(boards.flatMap(b => b.impacts.map(e => e.arrow)));
if (boards.some(b => b.exposedDamage.some(e => allSolidArrows.has(e.arrow)))) {
    throw new Error("One consumed arrow was also reported as exposed damage.");
}
let screenIntercept = flightProbe ? { status:flightProbe.status, actor:flightProbe.actor, wing:flightWing, site:flightSite,
    legs:flightProbe.legs, front:flightProbe.front, flightFrame, firstFlightDeparture, matchedPanelImpact:null } : null;
if (flightProbe?.launch) {
    const expected=flightProbe.launch.forecast;
    if (!flightFrame?.shot || expected.arrow !== flightFrame.shot.arrow ||
        expected.shooter !== flightFrame.shot.shooter || expected.shooterGeneration !== flightFrame.shot.shooterGeneration ||
        flightFrame.shot.screen !== flightWing || flightFrame.shot.secondsToActor < .53) {
        throw new Error("Shot used for movement is not from the original grounded actor and visible frame.");
    }
    const hit = boards[flightWing].impacts.find(impact => impact.arrow === String(expected.arrow) &&
        impact.shooter === `${expected.shooter}:${expected.shooterGeneration}` && impact.step > flightFrame.step);
    if (flightProbe.status === 'panel_first_impact' && (!hit || !flightProbe.evade ||
        ![0,1,2].some(i=>hit.part===`Cloudbreak.FieldScreen.${flightSite}.Panel.${i}`))) {
        throw new Error("Claimed interception has no paired native flight and first wood contact.");
    }
    screenIntercept.matchedPanelImpact = hit ?? null;
    screenIntercept.playerEvadedBeforeContact = !!hit && !!firstFlightDeparture && firstFlightDeparture.step < hit.step;
}
let coverWalk = routeProbe ? { status: routeProbe.status, nativeEndpointsVerified: false } : null;
if (routeProbe?.status === "sheltered") {
    const matchesEndpoint = (step, feet) => routeSamples.find(s => s.step === step && s.grounded && s.alive &&
        s.feet.every((v, i) => Math.abs(v - feet[i]) < 0.002));
    const checkpoints = [matchesEndpoint(routeProbe.step, routeProbe.from),
        ...[routeProbe.sideObserved, routeProbe.clearanceObserved, routeProbe.shelterObserved]
            .map(e => matchesEndpoint(e.step, e.feet))];
    const sideHit = boards[0].exposedDamage.find(e => e.step === routeProbe.sideDamage.step &&
        e.arrow === routeProbe.sideDamage.arrow && e.shooter === routeProbe.sideDamage.shooter &&
        e.actor.split(":")[0] === String(routeProbe.actor));
    if (checkpoints.some(e => !e) || !sideHit || !(checkpoints[1].step < sideHit.step && sideHit.step < checkpoints[2].step)) {
        throw new Error("Reported west-screen walk lacks its original grounded checkpoints or paired exposed hit.");
    }
    const crossing = routeSamples.filter(s => s.step >= checkpoints[2].step);
    coverWalk = { status: routeProbe.status, nativeEndpointsVerified: true, actor: routeProbe.actor,
        checkpoints, sideHit, crossingSamples: crossing.length,
        crossingGroundedSamples: crossing.filter(s => s.grounded && s.alive).length,
        crossingNorthmostZ: Math.max(...crossing.map(s => s.feet[2])),
        distinctPanelImpactObservedInVisit: boards[0].impacts.length > 0,
        limit: "Sampled ordinary movement; missing first impact is not evidence of interception or immunity." };
}
for (const m of log.matchAll(/\[CloudbreakCarriageWalkBlock\] round=(\d+) lane=([01]) owner=(\d+:\d+) slot=(\d+) zone=(\d+) role=(\d+) station=([01]) cart=(\([^)]+\)) nextZ=([-\d.]+) feet=(\([^)]+\)) walkGoal=(\([^)]+\))/g)) {
    if (m[1] === visit) lanes[+m[2]].blockerTrace.push({ actor: m[3], slot: +m[4], zone: +m[5], role: +m[6],
        station: m[7] === "1", cart: m[8], nextZ: +m[9], feet: m[10], walkGoal: m[11] });
}
for (const m of log.matchAll(/\[CloudbreakCounterpush\] transition=(dispatch|home) tick=(\d+)(?: opening=([01]) file=(\d+) interior=(\d+))?/g)) {
    counterpush.transitions.push({ kind: m[1], tick: +m[2], opening: m[3] == null ? null : +m[3],
        file: m[4] == null ? null : +m[4], interior: m[5] == null ? null : +m[5] });
}
for (const m of log.matchAll(/\[CloudbreakCounterpushGuard\] tick=(\d+) front=(-1|[01]) gate=([01])\/(\d+)\/(\d+)\/(\d+) breach=([01])\/(\d+)\/(\d+)\/(\d+)(?: reserve=(\d+)\/(\d+))?/g)) {
    const opening = (i, r) => ({ usable: m[i] === "1", groundedTargets: +m[i+1], availableGuards: +m[i+2],
        postedGuards: +m[i+3], readyReserves: m[r] == null ? null : +m[r] });
    counterpush.guardAssembly.push({ tick: +m[1], front: +m[2], gate: opening(3,11), breach: opening(7,12) });
}
// A supply shot is meaningful only after the same carrier actually collected
// and returned. Match each later release to that carrier's recorded baseline.
const stocked = new Map(), returned = new Map();
for (const [eventOrdinal, line] of log.split(/\r?\n/).entries()) {
    const empty = /\[CloudbreakWallSupplyEmpty\] tick=(\d+) wing=([01]) actor=(\d+:\d+) stock=0 quiver=(\d+) limit=(\d+)/.exec(line);
    if (empty) {
        const [, tick, wing, actor, quiver, limit] = empty;
        supplyEmptyWitnesses[+wing].push({ tick: +tick, actor, quiver: +quiver, limit: +limit, eventOrdinal });
    }
    const carry = /\[CloudbreakWallSupply\] tick=(\d+) wing=([01]) state=(\w+) actor=(\d+:\d+) stage=(\d+) stock=(\d+) quiver=(-?\d+)->(-?\d+) amount=(\d+)(?: file=(\w+))?/.exec(line);
    if (carry) {
        const [, rawTick, rawWing, state, actor, leg, stock, from, to, amount, file] = carry;
        const tick = +rawTick, wing = +rawWing;
        supplyTrace[wing].observe({ actor, file, tick, state, leg:+leg, eventOrdinal });
        if (state === "collected") {
            if (+to - +from !== +amount || +amount <= 0) throw new Error("Nonconserving supply transfer.");
            const e = { tick: +tick, actor, stockAfter: +stock, amount: +amount, before: +from, after: +to };
            supply[+wing].collection.push(e);
            // A previous return is not evidence for this new pickup.
            returned.delete(actor);
            stocked.set(actor, { wing: +wing, e });
        } else if (state === "returned" && stocked.get(actor)?.wing === +wing) returned.set(actor, { wing: +wing, tick: +tick });
    }
    const shot = /\[CloudbreakWallSupplyShot\] step=(\d+) actor=(\d+:\d+) target=(\d+:\d+) event=(\d+) release=(\d+) returnBaseline=(\d+) hp=([\d.]+)->([\d.]+)/.exec(line);
    if (shot && returned.has(shot[2]) && +shot[5] > +shot[6] && +shot[7] > +shot[8]) {
        const [, step, actor, target, event, release, baseline, before, after] = shot;
        const owner = returned.get(actor);
        supply[owner.wing].returnFire.push({ step: +step, returnTick: owner.tick, actor, target,
            event, arrow: release, baseline, before: +before, after: +after });
    }
}
counterpush.sortieCohorts = readSortieCohorts(log, visit);
for (const [wing, state] of supply.entries()) {
    // Reconstruct the box side independently of the inventory deltas above.
    // Snapshots may straddle multiple transfers or end before the durable log.
    // Count real zero / rejection only with an unbroken chain from entry.
    const initial = arrowReview?.initial?.[wing] ?? state.startingStock;
    let stock = initial, lastTick = -1, throughSnapshot = state.lastStock === stock ? 0 : -1;
    const reachable = new Set([stock]);
    let invalidTransfer = null;
    for (const [index, e] of state.collection.entries()) {
        if (stock == null || e.tick < lastTick || stock-e.amount !== e.stockAfter || e.stockAfter < 0) {
            invalidTransfer = { index, expectedBefore: stock, ...e };
            break;
        }
        stock = e.stockAfter;
        lastTick = e.tick;
        reachable.add(stock);
        if (state.lastStock === stock) throughSnapshot = index+1;
    }
    const unmatchedStocks = [...supplySampledStocks[wing]].filter(n => !reachable.has(n));
    const status = initial == null || state.lastStock == null ? "snapshot_missing" :
        invalidTransfer || unmatchedStocks.length || throughSnapshot < 0 ? "unreconciled" :
        !state.collection.length ? "unchanged_no_transfer" :
        stock === state.lastStock ? "reconciled" : "log_tail_after_last_snapshot";
    state.stockReconciliation = { status, initial, lastLogged: stock, throughSnapshot, unmatchedStocks, invalidTransfer };
    const { visits, fault, size } = supplyTrace[wing];
    const cancellations = { beforePickup: {}, afterPickup: {} };
    for (const v of visits) if (v.exit && v.exit.reason !== "returned") {
        const stage = v.pickupTick === null ? cancellations.beforePickup : cancellations.afterPickup;
        stage[v.exit.reason] = (stage[v.exit.reason] ?? 0) + 1;
    }
    state.demand = { status: fault ? "unreconciled_visit_trace" : size >= 128 ? "trace_cap_reached" :
        visits.length ? "observed_reservations_only" : "no_logged_reservations",
        traceSize: size, fault, cancellations, visits };
    // A zero screenshot or stock snapshot alone cannot prove a safe rejected
    // request. Require the logged last return/release, so a new applicant is
    // not misclassified while the existing carrier still holds the rack.
    const lastVisit = visits.findLast(v => v.pickupTick != null);
    const freed = lastVisit?.laneRelease ?? lastVisit?.exit;
    if (status === "reconciled" && initial === 96 && state.firstEmptyStep != null && state.lastStock === 0 &&
        !fault && size < 128 && freed && lastVisit.pickupTick === lastTick) {
        state.emptyDemand = supplyEmptyWitnesses[wing].find(w => w.tick >= freed.tick && w.eventOrdinal > freed.eventOrdinal &&
            w.quiver <= 4 && w.quiver < w.limit) ?? null;
    }
}
const battlementMatches = [...log.matchAll(/^\[CloudbreakBattlement\] visit=(\d+) step=(\d+) passed=(\d+)\/(\d+) archery_gaps=(\d+) battery_gaps=(\d+)\r?$/gm)]
    .filter(m => m[1] === visit);
let battlement = null;
if (battlementMatches.length) {
    const [, , step, passed, probes, archeryGaps, batteryGaps] = battlementMatches[0];
    if (battlementMatches.length !== 1 || +step > launch.firstCombatStep || +passed !== +probes ||
        +probes < 60 || +archeryGaps !== 17 || +batteryGaps !== 1) {
        throw new Error('The full authored battlement admission does not agree with the current battle visit.');
    }
    battlement = { step: +step, passed: +passed, probes: +probes, archeryGaps: +archeryGaps, batteryGaps: +batteryGaps };
}
let wallWalkView = null;
if (wallView) {
    const checkpoints = wallView.legs.filter(leg => leg.reached).map(leg => {
        const row = wallViewRows.get(leg.reached.frame);
        if (!row || row.step !== leg.reached.step || row.step <= leg.submitStep ||
            row.feet.some((v, i) => v !== leg.reached.feet[i])) throw new Error('A wall-walk endpoint has no exact grounded source frame.');
        return { name: leg.name, goal: leg.goal, ...row };
    });
    function attachGrounding(capture, at, w) {
        if (!capture) return;
        const near = wallViewFrameBounds.filter(row => Math.abs(row.frame-capture.frame) <= 12 &&
            row.feet.every((v,i) => Math.abs(v-at[i]) < .08) &&
            (!w || row.witness && row.witness.boomHit === w.boomHit &&
                row.witness.eye.every((v,i) => Math.abs(v-w.eye[i]) < .11) &&
                row.witness.forward.every((v,i) => Math.abs(v-w.forward[i]) < .012) &&
                wallIds(row.witness.centralBodies).join() === wallIds(w.centralBodies).join()));
        const exact = near.find(row => row.frame === capture.frame);
        const before = near.findLast(row => row.frame < capture.frame);
        const after = near.find(row => row.frame > capture.frame);
        capture.grounding = exact ? { exact } : before && after && after.step-before.step <= 24 ? { before, after } : null;
    }
    wallWalkView = { status: wallView.status, wing: wallView.wing, checkpoints, last:wallView.last, capture:wallCapture };
    attachGrounding(wallCapture, wallView.last.feet, wallContrast?.reference);
    if (wallContrast) {
        const before = wallContrastRows.get(wallView.last.frame);
        if (!before?.witness) throw new Error("Wall crowd baseline lacks a same-frame camera and roster observation.");
        const b = before.witness;
        const previousIds = wallIds(b.centralBodies);
        const after = wallContrastRows.get(wallContrast.second?.frame);
        let departed = null;
        if (wallAfterCapture) {
            const a = after?.witness;
            const ids = wallIds(a?.centralBodies);
            departed = previousIds.filter(id => !ids.includes(id));
            if (!a || departed.length < 2 || ids.length > previousIds.length || a.boomHit !== b.boomHit ||
                a.eye.some((v,i) => Math.abs(v-b.eye[i]) >= .11) || a.forward.some((v,i) => Math.abs(v-b.forward[i]) >= .012) ||
                after.feet.some((v,i) => Math.abs(v-before.feet[i]) >= .075)) throw new Error("Material change other than the roster invalidated this wall contrast.");
            attachGrounding(wallAfterCapture, after.feet, a);
        }
        wallWalkView.contrast = { status: wallContrast.status, before, after: after ?? null, departed,
            afterCapture: wallAfterCapture, comparableFrames: wallContrast.eligibleFrames, latest: wallContrast.latest };
    }
}
if (screenCapture && !screenArtAnchor) throw new Error("Field screen capture has no same-visit board binding and stable player position.");
if (screenCapture) {
    const exact = screenArtFrames.find(r => r.frame === screenCapture.frame);
    const before = screenArtFrames.findLast(r => r.frame < screenCapture.frame);
    const after = screenArtFrames.find(r => r.frame > screenCapture.frame);
    screenCapture.grounding = exact ? { exact } : before && after && after.step-before.step <= 24 ? { before, after } : null;
}
const screenReview = screenArt ? { status: screenArt.status, wing: screenArt.wing, anchor: screenArtAnchor, capture: screenCapture } : null;
const arrowSupplyReview = arrowReview ? { wing: arrowReview.wing, menuEntryStock: arrowReview.initial,
    captures: arrowReviews.map(o => {
        if (!o.anchor) throw new Error("Arrow reserve capture lacks its original same-visit stock and grounded stance.");
        const exact = o.near.find(row => row.frame === o.capture.frame);
        const before = o.near.findLast(row => row.frame < o.capture.frame);
        const after = o.near.find(row => row.frame > o.capture.frame);
        const bracket = exact ? { exact } : before && after && after.step-before.step <= 24 ? { before, after } : null;
        return { stock:o.at.stock, anchor:o.anchor, capture:o.capture, bracket };
    }) } : null;
console.log(JSON.stringify({ status: launch.status, pid: launch.pid, visit, sha256: launch.sha256, side: launch.side,
    samples, lastObservedFightingStep: priorStep, lanes, boards, coverWalk, screenIntercept, battlement, wallWalkView, screenReview, supply, arrowSupplyReview, counterpush, finalPhase: launch.lastPhase }, null, 2));

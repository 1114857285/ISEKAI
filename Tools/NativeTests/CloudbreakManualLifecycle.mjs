const fullRoster = [144, 96];
const reserveCapacity = 96;
const outcomeNames = [null, null, "attackers_win", "defenders_win", "draw",
    "attackers_withdrew", "defenders_withdrew", "integrity_lost"];
const same = (a, b) => a?.length === b.length && b.every((v, i) => v === a[i]);

// Parse only the native writer's lifecycle records; battle results are joined
// to the read-only frame archive separately. No inference from an OS exit.
export function readVisitLog(log) {
    const visits = new Map();
    const issues = [];
    let current;
    const signal = /^\[CloudbreakVisit\] (staged|fighting|settlement|returned|return_physics|return_cleanup|return_destination_pending|return_destination_recovered)=(\d+) (.*)$/;
    const int = (row, key) => /^\d+$/.test(row[key]) && Number.isSafeInteger(+row[key]) ? +row[key] : null;
    const pair = (row, key) => {
        const values = /^\d+\/\d+$/.test(row[key]) ? row[key].split("/").map(Number) : null;
        return values?.every(Number.isSafeInteger) ? values : null;
    };
    for (const line of log.split(/\r?\n/)) {
        const m = signal.exec(line);
        if (!m) continue;
        const [ , kind, idText, tail ] = m;
        const id = +idText;
        const fields = Object.fromEntries(tail.split(/ +/).map(s => s.split("=", 2)));
        if (kind === "staged") {
            if (!Number.isSafeInteger(id) || id <= (current?.id ?? 0)) {
                issues.push({ id, kind, reason:"reused_visit_id" });
                continue;
            }
            current = { id, side:fields.side === "attack" ? "attackers" : fields.side === "defense" ? "defenders" : null,
                source:fields.source, arena:int(fields, "arena_node"), movement:int(fields, "movement_visit"),
                previous:current?.id ?? null, firstFrame:null, lastFightingStep:null, recapFrame:null,
                firstSupply:null, debit:null, observationError:null };
            visits.set(id, current);
            continue;
        }
        if (id !== current?.id || current[kind]) {
            issues.push({ id, kind, reason:"wrong_or_repeated_lifecycle_event" });
            continue;
        }
        switch (kind) {
        case "fighting":
            if (current.settlement || current.returned || current.return_cleanup) issues.push({ id, kind, reason:"event_out_of_order" });
            current.fighting = { step:int(fields, "step"), roster:[int(fields, "attack"), int(fields, "defense")] };
            break;
        case "settlement":
            if (!current.fighting || current.returned || current.return_cleanup) issues.push({ id, kind, reason:"event_out_of_order" });
            current.settlement = { outcome:int(fields, "outcome"), remaining:[int(fields, "attack_alive"), int(fields, "defense_alive")],
                decision:int(fields, "decision_step"), verified:int(fields, "verified_roster_step") };
            break;
        case "returned":
            if (current.return_cleanup) issues.push({ id, kind, reason:"event_out_of_order" });
            current.returned = { movement:int(fields, "movement_visit"), control:[int(fields, "controller"), int(fields, "character"), int(fields, "hurtbox")] };
            break;
        case "return_destination_pending":
            if (!current.returned || current.return_physics || current.return_cleanup) issues.push({ id, kind, reason:"event_out_of_order" });
            current[kind] = { previous:int(fields, "previous_physics") };
            break;
        case "return_physics":
            if (!current.returned || current.return_cleanup) issues.push({ id, kind, reason:"event_out_of_order" });
            current[kind] = { ready:int(fields, "campaign_ready"), arena:int(fields, "arena_owned"), previous:int(fields, "previous_physics") };
            break;
        case "return_cleanup":
            if (!current.returned) issues.push({ id, kind, reason:"event_out_of_order" });
            current.return_cleanup = { flags:[int(fields, "clean"), int(fields, "player"), int(fields, "scope")],
                combat:fields.combat_projectiles===undefined ? undefined : pair(fields, "combat_projectiles"),
                groups:["roster", "geometry", "fixtures", "masonry", "siege_projectiles"].map(k => pair(fields, k)) };
            break;
        case "return_destination_recovered":
            if (!current.return_destination_pending || !current.return_physics || !current.return_cleanup)
                issues.push({ id, kind, reason:"event_out_of_order" });
            current[kind] = { destination:int(fields, "destination_physics") };
            break;
        }
    }
    return { visits, issues };
}

export function observeVisitFrame(parsed, frame) {
    const b = frame.summary?.cloudbreakBattle;
    if (!b || !["fighting", "settlement"].includes(b.phase)) return;
    const v = parsed.visits.get(b.visitId);
    if (!v || !v.fighting || b.side !== v.side || b.roundId !== v.id || !Number.isSafeInteger(b.physicsStep) ||
        !same([b.attackInitial, b.defenseInitial], fullRoster) || b.physicsStep < v.fighting.step ||
        v.id < (parsed.latestObservedVisit ?? 0)) {
        if (v) v.observationError ??= "frame_not_bound_to_engaged_visit";
        else if (!parsed.issues.some(i => i.id === b.visitId && i.kind === "frame"))
            parsed.issues.push({ id:b.visitId, kind:"frame", reason:"no_native_engagement" });
        return;
    }
    parsed.latestObservedVisit = v.id;
    if (b.phase === "settlement") {
        if (typeof v.settlement?.verified !== "number" || b.physicsStep !== v.settlement.verified ||
            b.outcome !== v.settlement.outcome || !same([b.attackRemaining, b.defenseRemaining], v.settlement.remaining)) {
            v.observationError ??= "recap_does_not_match_native_outcome";
        } else {
            v.recapFrame ??= frame.frameId;
        }
        return;
    }
    if (v.recapFrame != null || b.physicsStep < (v.lastFightingStep ?? 0) ||
        (Number.isSafeInteger(v.settlement?.decision) && b.physicsStep > v.settlement.decision)) {
        v.observationError ??= "fighting_resumed_inside_a_finished_or_older_visit";
        return;
    }
    v.firstFrame ??= frame.frameId;
    v.lastFightingStep = b.physicsStep;
    const stock = b.wallArrowSupply;
    if (!Array.isArray(stock) || stock.length !== 2 || !stock.every(s =>
        Number.isInteger(s?.stock) && s.stock >= 0 && s.stock <= reserveCapacity && Number.isInteger(s.transfers) && s.transfers >= 0)) return;
    const observed = { frame:frame.frameId, step:b.physicsStep, stock:stock.map(s => s.stock), transfers:stock.map(s => s.transfers) };
    v.firstSupply ??= observed;
    if (stock.some(s => s.stock < reserveCapacity && s.transfers > 0)) v.debit ??= observed;
}

function result(v) {
    const s = v.settlement;
    if (!s || s.decision !== s.verified || s.decision < v.fighting?.step || v.recapFrame == null ||
        !s.remaining.every((n, i) => Number.isInteger(n) && n >= 0 && n <= fullRoster[i])) return null;
    const [a, d] = s.remaining;
    const valid = [false, false, a > 0 && d === 0, a === 0 && d > 0, a === 0 && d === 0,
        v.side === "attackers", v.side === "defenders", false];
    return valid[s.outcome] ? outcomeNames[s.outcome] : null;
}

export function finishVisitAudit(parsed) {
    const visits = [...parsed.visits.values()];
    for (const v of visits) {
        const issue = parsed.issues.find(i => i.id === v.id);
        v.engagementObserved = Boolean(!v.observationError && !issue && v.firstFrame != null && v.fighting?.step > 0 && same(v.fighting.roster, fullRoster));
        v.outcomeObserved = v.engagementObserved ? result(v) : null;
        const combat=v.return_cleanup?.combat;
        v.combatCleanupObserved=Boolean(combat?.[0]===0);
        const late=v.return_destination_pending, physics=v.return_physics, fresh=v.return_destination_recovered;
        v.deferredDestinationRecovered=Boolean(late && physics?.ready===0 && Number.isSafeInteger(late.previous) &&
            physics.previous===late.previous && fresh?.destination>0 &&
            (physics.arena===0 || (physics.arena===1 && late.previous>0 && fresh.destination!==late.previous)) &&
            same(v.return_cleanup?.flags,[0,1,1]) && v.combatCleanupObserved);
        v.cleanedAndReturned = Boolean(!issue && same(v.returned?.control, [1, 1, 1]) && v.movement > 0 &&
            v.returned?.movement > v.movement && (!late && same(v.return_cleanup?.flags, [1, 1, 1]) || v.deferredDestinationRecovered) &&
            (combat===undefined || v.combatCleanupObserved) &&
            v.return_cleanup.groups.every((g, i) => g?.[0] === 0 && (i === 0 ? g[1] === 239 : g[1] >= (i === 4 ? 0 : 1))));
    }
    const transitions = [];
    for (const next of visits) {
        const old = parsed.visits.get(next.previous);
        if (!old || !old.cleanedAndReturned || !old.outcomeObserved || !next.engagementObserved ||
            next.movement <= old.returned.movement || !old.arena || old.arena !== next.arena || old.recapFrame >= next.firstFrame ||
            !["recap_rematch", "arena_menu"].includes(next.source) ||
            (old.deferredDestinationRecovered && next.source!=="arena_menu")) continue;
        const kind = next.source === "arena_menu" ? "menu_reentry" : next.side === old.side ? "same_side_rematch" : "switch_side_rematch";
        const first = next.firstSupply;
        transitions.push({ from:old.id, to:next.id, kind, oldOutcome:old.outcomeObserved,
            combatCleanupObserved:old.combatCleanupObserved,
            resetObserved:Boolean(old.debit && first?.frame === next.firstFrame && same(first.stock, [reserveCapacity, reserveCapacity]) &&
                same(first.transfers, [0, 0])), oldDebit:old.debit, newInitialSupply:first });
    }
    return { status:parsed.issues.length || visits.some(v => v.observationError) ? "inconsistent_archive" :
        transitions.length ? "same_process_reentry_observed" : "reentry_not_observed",
        visits, transitions, issues:parsed.issues };
}

// Read native lines from one visit. Army headcounts or a dispatch event alone
// cannot identify who crossed, fought, and came back on the courtyard floor.
export function readSortieCohorts(log, visit) {
    const cohorts = new Map();
    for (const line of log.split(/\r?\n/)) {
        const member = /\[CloudbreakCounterpushMember\] visit=(\d+) sortie=(\d+) step=(\d+) phase=(assigned|outside|recall|return_entry|court) actor=(\d+:\d+) front=([01])/.exec(line);
        const melee = /\[CloudbreakCounterpushDamage\] visit=(\d+) sortie=(\d+) step=(\d+) actor=(\d+:\d+) target=(\d+:\d+) event=(\d+) hp=([\d.]+)->([\d.]+)/.exec(line);
        if ((member ?? melee)?.[1] !== String(visit)) continue;
        const [, , serial, at] = member ?? melee;
        const step = +at;
        if (!cohorts.has(serial)) cohorts.set(serial, { sortie:+serial, front:null, recall:null, errors:[], byActor:new Map() });
        const c = cohorts.get(serial);
        const bad = reason => c.errors.push({ step, reason });
        if (member) {
            const [, , , , phase, actor, rawFront] = member;
            const front = +rawFront, a = c.byActor.get(actor);
            // Only return_entry reports the observed opening, which may be
            // different when the originally assigned exit is obstructed.
            if (phase === "return_entry") {
                if (!a || a.outside == null || c.recall == null || step < c.recall || step <= a.outside || a.reentry || a.court != null)
                    bad("reentry_without_same_returning_member");
                else a.reentry = { step, front };
                continue;
            }
            c.front ??= front;
            if (c.front !== front) bad("changed_opening");
            else if (phase === "recall") {
                if (actor !== "0:0" || c.recall != null || c.byActor.size < 3 ||
                    [...c.byActor.values()].some(a => step < (a.melee?.step ?? a.outside ?? a.assigned))) bad("invalid_recall");
                else c.recall = step;
            } else if (phase === "assigned") {
                if (actor.startsWith("0:") || actor.endsWith(":0") || a || c.byActor.size >= 6 || c.recall != null) bad("invalid_assignment");
                else c.byActor.set(actor, { actor, assigned:step, outside:null, melee:null, reentry:null, court:null });
            } else if (phase === "outside") {
                if (!a || step <= a.assigned || c.recall != null || a.outside != null) bad("outside_without_same_active_member");
                else a.outside = step;
            } else if (!a || a.outside == null || c.recall == null || step < c.recall || a.court != null ||
                (a.reentry && step <= a.reentry.step)) bad("court_without_same_returning_member");
            else a.court = step;
        } else {
            const [, , , , actor, target, sequence, before, after] = melee;
            const a = c.byActor.get(actor);
            if (!a || a.outside == null || step < a.outside || c.recall != null || a.melee || !(+before > +after)) bad("no_exterior_damage_from_same_member");
            else a.melee = { step, target, sequence:+sequence, before:+before, after:+after };
        }
    }
    return [...cohorts.values()].map(c => {
        const { byActor, ...header } = c;
        const members = [...byActor.values()];
        const intact = c.errors.length || members.length < 3 ? [] :
            members.filter(a => a.outside != null && a.melee && a.court != null);
        return { ...header, members, intactWitnesses: intact.map(a => a.actor),
            sameOpeningWitnesses: intact.filter(a => a.reentry?.front === c.front).map(a => a.actor),
            reroutedWitnesses: intact.filter(a => a.reentry && a.reentry.front !== c.front).map(a => a.actor) };
    });
}

import { test } from "node:test";
import assert from "node:assert/strict";
import { finishVisitAudit, observeVisitFrame, readVisitLog } from "./CloudbreakManualLifecycle.mjs";

const prefix = "[CloudbreakVisit] ";
const events = (side = "defense") => [
    "staged=1 side=attack movement_visit=1 arena_node=11 source=arena_menu",
    "fighting=1 step=2 attack=144 defense=96",
    "settlement=1 outcome=5 attack_alive=25 defense_alive=41 decision_step=20 verified_roster_step=20",
    "returned=1 movement_visit=2 controller=1 character=1 hurtbox=1",
    "return_cleanup=1 clean=1 player=1 scope=1 roster=0/239 geometry=0/133 fixtures=0/8 masonry=0/2 siege_projectiles=0/1",
    `staged=2 side=${side} movement_visit=3 arena_node=11 source=recap_rematch`,
    "fighting=2 step=2 attack=144 defense=96",
].map(line => prefix + line).join("\n");
const frame = (visit, frameId, fields) => ({ frameId, summary:{ cloudbreakBattle:{ visitId:visit, roundId:visit,
    attackInitial:144, defenseInitial:96, physicsStep:3, phase:"fighting", side:visit===1 ? "attackers" : "defenders", ...fields } } });
const reserve = (a, b, x, y) => [{ stock:a, transfers:x }, { stock:b, transfers:y }];
const frames = () => [frame(1, 3, { wallArrowSupply:reserve(96,96,0,0) }), frame(1, 5, { wallArrowSupply:reserve(88,96,1,0) }),
    frame(1, 8, { phase:"settlement", outcome:5, attackRemaining:25, defenseRemaining:41, physicsStep:20 }),
    frame(2, 14, { wallArrowSupply:reserve(96,96,0,0) })];
function audit(log, rows) {
    const state = readVisitLog(log);
    for (const row of rows) observeVisitFrame(state, row);
    return finishVisitAudit(state);
}

test("native withdrawal, clean former visit and current alternate side; verified first stock counters", () => {
    const r = audit(events(), frames());
    assert.equal(r.status, "same_process_reentry_observed");
    assert.equal(r.transitions[0].kind, "switch_side_rematch");
    assert.equal(r.transitions[0].oldOutcome, "attackers_withdrew");
    assert.equal(r.transitions[0].resetObserved, true);
});
test("same side also works, but a reset needs old debit and the first cold stock frame", () => {
    const rows = frames().filter(f => f.frameId !== 5);
    rows.at(-1).summary.cloudbreakBattle.side = "attackers";
    const r = audit(events("attack"), rows);
    assert.equal(r.transitions[0].kind, "same_side_rematch");
    assert.equal(r.transitions[0].resetObserved, false);
    const late = frames();
    late.at(-1).summary.cloudbreakBattle.wallArrowSupply = reserve(88,96,1,0);
    late.push(frame(2, 20, { wallArrowSupply:reserve(96,96,0,0) }));
    assert.equal(audit(events(), late).transitions[0].resetObserved, false);
});
test("retained entity, mismatched round or mismatched recap cannot certify reentry", () => {
    assert.equal(audit(events().replace("roster=0/239", "roster=1/239"), frames()).transitions.length, 0);
    const stale = frames();
    stale.at(-1).summary.cloudbreakBattle.roundId=1;
    assert.equal(audit(events(), stale).transitions.length, 0);
    const recap = frames();
    recap[2].summary.cloudbreakBattle.defenseRemaining=42;
    assert.equal(audit(events(), recap).transitions.length, 0);
});
test("ordinary battle projectile cleanup is separately observed and fails on residue", () => {
    const add = receipt => events().replace("siege_projectiles=0/1", `siege_projectiles=0/1 combat_projectiles=${receipt}`);
    assert.equal(audit(events(), frames()).transitions[0].combatCleanupObserved, false);
    assert.equal(audit(add("0/2"), frames()).transitions[0].combatCleanupObserved, true);
    assert.equal(audit(add("1/2"), frames()).transitions.length, 0);
    assert.equal(audit(add("0/?"), frames()).transitions.length, 0);
});
test("a clean late destination permits only fresh ordinary-menu reentry, after its own receipt", () => {
    const pending = prefix + "return_destination_pending=1 previous_physics=10\n";
    const physics = prefix + "return_physics=1 campaign_ready=0 arena_owned=1 previous_physics=10 destination_physics=10\n";
    const recovered = prefix + "return_destination_recovered=1 destination_physics=11\n";
    const late = events().replace(prefix + "return_cleanup=1 clean=1", pending + physics + prefix + "return_cleanup=1 clean=0")
        .replace("siege_projectiles=0/1\n", "siege_projectiles=0/1 combat_projectiles=0/2\n" + recovered)
        .replace("source=recap_rematch", "source=arena_menu");
    const resumed = audit(late,frames());
    assert.equal(resumed.status,"same_process_reentry_observed");
    assert.equal(resumed.transitions[0].kind,"menu_reentry");
    assert.equal(resumed.visits[0].deferredDestinationRecovered,true);
    for (const bad of [late.replace(recovered,""), late.replace(recovered,recovered.replace("=11","=10")),
        late.replace(recovered,prefix + "return_destination_recovered=2 destination_physics=11\n"),
        late.replace("scope=1","scope=0"), late.replace("combat_projectiles=0/2","combat_projectiles=1/2"),
        late.replace("movement_visit=3 arena_node=11 source=arena_menu","movement_visit=3 arena_node=11 source=recap_rematch")])
        assert.equal(audit(bad,frames()).transitions.length,0);
});
test("missing normal return event or process closure without new engagement is not reentry", () => {
    const absentReturn = events().split("\n").filter(line => !line.includes("returned=")).join("\n");
    assert.equal(audit(absentReturn, frames()).status, "inconsistent_archive");
    assert.equal(audit(events(), frames().slice(0, 3)).transitions.length, 0);
});
test("a win needs the living roster to corroborate the native result", () => {
    const won = events().replace("outcome=5 attack_alive=25 defense_alive=41", "outcome=2 attack_alive=25 defense_alive=0");
    const rows = frames();
    Object.assign(rows[2].summary.cloudbreakBattle, { outcome:2, defenseRemaining:0 });
    assert.equal(audit(won, rows).visits[0].outcomeObserved, "attackers_win");
    const bogus = won.replace("defense_alive=0", "defense_alive=1");
    rows[2].summary.cloudbreakBattle.defenseRemaining=1;
    assert.equal(audit(bogus, rows).visits[0].outcomeObserved, null);
});
test("a later stock frame cannot stand in for the first fighting frame; a finished visit cannot supply later debits", () => {
    const rows = frames();
    rows.splice(3, 0, frame(2, 13, {}));
    assert.equal(audit(events(), rows).transitions[0].resetObserved, false);
    rows.push(frame(1, 16, { wallArrowSupply:reserve(80,96,2,0) }));
    assert.equal(audit(events(), rows).status, "inconsistent_archive");
    const reopened = frames();
    reopened.splice(3, 0, frame(1, 11, { physicsStep:20, wallArrowSupply:reserve(80,96,2,0) }));
    assert.equal(audit(events(), reopened).status, "inconsistent_archive");
});

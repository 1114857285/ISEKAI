import test from "node:test";
import assert from "node:assert/strict";
import { readSortieCohorts } from "./CloudbreakSortieCohorts.mjs";

const member = (phase, actor, step, visit=3, front=1, sortie=1) =>
    `[CloudbreakCounterpushMember] visit=${visit} sortie=${sortie} step=${step} phase=${phase} actor=${actor} front=${front}`;
const damage = (actor, step, visit=3, hp="72.000->60.000") =>
    `[CloudbreakCounterpushDamage] visit=${visit} sortie=1 step=${step} actor=${actor} target=19:4 event=24 hp=${hp}`;
const issued = [member("assigned","14:2",12), member("assigned","15:1",12), member("assigned","16:1",12)];
const complete = [...issued, member("outside","14:2",20), damage("14:2",22), member("recall","0:0",30), member("court","14:2",41)];
const parse = rows => readSortieCohorts(rows.join("\n"),3);

test("one surviving actor is observable; other members are not inferred", () => {
    const [c] = parse([...complete, member("court","14:2",42,99)]);
    assert.deepEqual(c.errors, []);
    assert.deepEqual(c.intactWitnesses, ["14:2"]);
    assert.equal(c.members[1].court, null);
});
test("changed generation, unrelated hit, wrong opening or missing source movement fail closed", () => {
    for (const falsified of [
        complete.map(s=>s.replace("phase=court actor=14:2", "phase=court actor=14:3")),
        complete.map(s=>s.startsWith("[CloudbreakCounterpushDamage]") ? damage("15:1",22) : s),
        complete.map(s=>s.startsWith("[CloudbreakCounterpushDamage]") ? damage("14:2",22,3,"72.000->72.000") : s),
        complete.map(s=>s.includes("phase=outside") ? member("outside","14:2",20,3,0) : s),
        complete.filter(s=>!s.includes("phase=outside")),
        [...complete.slice(0,-2),member("court","14:2",29),member("recall","0:0",30)],
    ]) {
        const [c] = parse(falsified);
        assert.ok(c.errors.length);
        assert.deepEqual(c.intactWitnesses, []);
    }
});
test("older receipts and other visits cannot supply identity proof", () => {
    assert.deepEqual(parse(["[CloudbreakCounterpush] transition=dispatch tick=18 opening=0 file=6 interior=34"]), []);
    const [c] = parse(complete.map(s=>s.includes("phase=court") ? member("court","14:2",41,2) : s));
    assert.equal(c.members[0].court,null);
    assert.deepEqual(c.intactWitnesses, []);
});
test("physical return aperture is distinguished from already being inside the court", () => {
    const [historical] = parse(complete);
    assert.deepEqual(historical.sameOpeningWitnesses, []);
    for (const front of [0,1]) {
        const [c] = parse([...complete.slice(0,-1),member("return_entry","14:2",36,3,front),complete.at(-1)]);
        assert.deepEqual(c.errors, []);
        assert.deepEqual(c.sameOpeningWitnesses, front === 1 ? ["14:2"] : []);
        assert.deepEqual(c.reroutedWitnesses, front === 0 ? ["14:2"] : []);
    }
    const [unrelated] = parse([...complete.slice(0,-1),member("return_entry","14:3",36),complete.at(-1)]);
    assert.deepEqual(unrelated.sameOpeningWitnesses, []);
    assert.equal(unrelated.errors[0].reason, "reentry_without_same_returning_member");
});
test("cross-visit, pre-recall and reverse-order receipts cannot certify the aperture", () => {
    const [foreign] = parse([...complete.slice(0,-1),member("return_entry","14:2",36,2),complete.at(-1)]);
    assert.deepEqual(foreign.sameOpeningWitnesses, []);
    for (const inserted of [
        [...complete.slice(0,-2),member("return_entry","14:2",26),...complete.slice(-2)],
        [...complete.slice(0,-1),member("return_entry","14:2",44),complete.at(-1)],
    ]) {
        const [c] = parse(inserted);
        assert.ok(c.errors.length);
        assert.deepEqual(c.sameOpeningWitnesses, []);
    }
});

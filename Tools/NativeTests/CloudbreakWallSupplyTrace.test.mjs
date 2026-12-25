import { test } from "node:test";
import assert from "node:assert/strict";
import { WallSupplyTrace } from "./CloudbreakWallSupplyTrace.mjs";

const visit = (rows) => {
    const trace = new WallSupplyTrace();
    rows.forEach(([actor,state,leg], i) => trace.observe({ actor,state,leg,tick:i+1,eventOrdinal:i+1 }));
    return trace;
};
const a = "4:1", b = "5:1";
const first = [[a,"depart",0],[a,"collected",1]];

test("former carrier and new pickup holder can overlap only after lane release", () => {
    const ok = visit([...first,[a,"lane_released",3],[b,"depart",0],[a,"returned",3],[b,"collected",1]]);
    assert.equal(ok.fault,null);
    assert.deepEqual(ok.visits[1].overlappingReturns,[a]);
    assert.equal(ok.holder.actor,b);
    assert.equal(ok.visits[0].laneRelease.tick,3);
    assert.ok(visit([...first,[b,"depart",0]]).fault);
});

test("legacy trace releases on return and no off-rack, duplicate or regenerated holder is accepted", () => {
    const legacy=visit([...first,[a,"returned",3],[b,"depart",0],[b,"collected",1]]);
    assert.equal(legacy.fault,null);
    assert.deepEqual(legacy.visits[1].overlappingReturns,[]);
    assert.ok(visit([...first,[a,"lane_released",2]]).fault);
    assert.ok(visit([...first,[a,"lane_released",3],[a,"collected",1]]).fault);
    assert.ok(visit([...first,["4:2","lane_released",3]]).fault);
});

test("aborting the detached return cannot terminate the next actor's pickup", () => {
    const trace=visit([...first,[a,"lane_released",3],[b,"depart",0],[a,"return_reentered_lane",3],
        [b,"collected",1],[b,"lane_released",3],[b,"returned",3]]);
    assert.equal(trace.fault,null);
    assert.equal(trace.visits[0].exit.reason,"return_reentered_lane");
    assert.equal(trace.visits[1].pickupTick,6);
    assert.equal(trace.visits[1].exit.reason,"returned");
    assert.equal(trace.holder,null);
});

test("one paid trip can yield and resume without a second pickup or touching a follower", () => {
    const trace=visit([...first,[a,"return_paused",2],[a,"return_resumed",3],[a,"lane_released",3],
        [b,"depart",0],[a,"return_paused",3],[b,"collected",1],[a,"return_resumed",3],[a,"returned",3]]);
    assert.equal(trace.fault,null);
    assert.deepEqual(trace.visits[0].interruptions,[{paused:3,resumed:4},{paused:7,resumed:9}]);
    assert.equal(trace.visits[0].pickupTick,2);
    assert.equal(trace.visits[0].exit.reason,"returned");
    assert.equal(trace.holder.actor,b);
});

test("unpaid, stale, or still paused return cannot certify a resumed trip", () => {
    assert.ok(visit([[a,"depart",0],[a,"return_paused",0]]).fault);
    assert.ok(visit([...first,[a,"return_resumed",2]]).fault);
    assert.ok(visit([...first,[a,"return_paused",2],["4:2","return_resumed",2]]).fault);
    assert.ok(visit([...first,[a,"return_paused",2],[a,"returned",3]]).fault);
    const expired=visit([...first,[a,"return_paused",2],[a,"lease_end",2],[b,"depart",0]]);
    assert.equal(expired.fault,null);
    assert.equal(expired.visits[0].exit.reason,"lease_end");
    assert.equal(expired.holder.actor,b);
});

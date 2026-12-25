const cancellations = new Set(["carrier_unavailable", "near_enemy", "action_committed",
    "under_pressure_or_off_deck", "lease_end", "blocked_segment", "walking_stalled", "return_reentered_lane"]);

// Observe one wing. The older trace has no lane_released event: in that
// version returning/cancelling both ended the trip and freed the rack.
export class WallSupplyTrace {
    visits = [];
    size = 0;
    fault = null;
    holder = null;
    #active = new Map();

    observe({ actor, file, tick, state, leg, eventOrdinal }) {
        ++this.size;
        const bad = reason => { this.fault ??= { reason, tick, actor, state }; };
        const active = this.#active.get(actor);
        if (state === "depart") {
            if (this.holder || active) { bad("depart_while_pickup_lane_or_actor_active"); return; }
            const visit = { actor, file: file ?? null, departTick: tick, pickupTick: null, laneRelease: null, exit: null,
                interruptions: [],
                overlappingReturns: [...this.#active.keys()] };
            this.visits.push(visit);
            this.holder = visit;
            this.#active.set(actor, visit);
            return;
        }
        const latest = active?.interruptions.at(-1);
        const paused = latest && latest.resumed === null;
        if (!active || tick < Math.max(latest?.resumed ?? latest?.paused ?? 0,
            active.laneRelease?.tick ?? active.pickupTick ?? active.departTick)) {
            bad("transition_without_same_live_carrier"); return;
        }
        if (state === "collected") {
            if (this.holder !== active || active.pickupTick !== null || leg !== 1) bad("duplicate_or_off_rack_pickup");
            else active.pickupTick = tick;
        } else if (state === "return_paused") {
            if (active.pickupTick === null || paused || (leg !== 2 && leg !== 3)) bad("pause_without_committed_return");
            else active.interruptions.push({ paused: tick, resumed: null });
        } else if (state === "return_resumed") {
            if (!paused || (leg !== 2 && leg !== 3)) bad("resume_without_same_paused_return");
            else latest.resumed = tick;
        } else if (state === "lane_released") {
            if (this.holder !== active || active.pickupTick === null || active.laneRelease || leg !== 3 || paused)
                bad("release_without_pickup_and_exit_leg");
            else {
                active.laneRelease = { tick, eventOrdinal };
                this.holder = null;
            }
        } else if (state === "returned" || cancellations.has(state)) {
            if (state === "returned" && (active.pickupTick === null || leg !== 3 || paused)) bad("return_without_pickup");
            active.exit = { tick, reason: state, leg, eventOrdinal };
            if (this.holder === active) this.holder = null;
            this.#active.delete(actor);
        } else bad("unrecognized_supply_transition");
    }
}

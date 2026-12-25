#include "legion_resident_motion_math.hlsli"
#include "legion_resident_airborne_math.hlsli"
#include "legion_resident_flight_kick.hlsli"

cbuffer MotionBatch : register(b0) {
    uint requestCount;
    uint bodyCount;
    uint2 step;
    uint2 previousStep;
    uint2 visit;
    uint residentEpoch;
    uint captureMotorWitness;
};

StructuredBuffer<MotionRequest> requests : register(t0);
RWStructuredBuffer<MotionResult> results : register(u0);
RWStructuredBuffer<uint> auditWords : register(u1);
RWStructuredBuffer<ResidentActor> actors : register(u2);
#if LEGION_RESIDENT_BODY_GPU_START
RWStructuredBuffer<MotionResult> bodySweepStarts : register(u3);
#endif
// Separate ABI from ResidentActor: its 80-byte layout is shared by body,
// projectile, rendering and trace shaders that do not need flight state.
struct ResidentFlight {
    float3 velocity; float airTime;
    float remaining; float groundY; uint entity; uint generation;
    uint life; uint epoch; uint2 simStep;
    uint active; uint pad0; uint pad1; uint pad2;
};
RWStructuredBuffer<ResidentFlight> flights : register(u4);
StructuredBuffer<ResidentFlightKick> flightKickMailbox : register(t2);

// Compare the step-local CPU record without copying full GPU positions to
// the application. The top bit means this exact position and branch mask
// can be used in the opt-in diagnostic visual; it is not gameplay state.
static const uint ExpectedFirstHit = 1u << 2;
static const uint ExpectedSupport = 1u << 4;
static const uint ExpectedMask = 28u | MotionPreSupportAccepted;
static const uint MotionAuditMatch = ResidentMotionAuditMatch;
static const float MotionAuditPositionMetres = 0.00025f;
static const uint AirborneMotion = 1u << 10, AirborneImpulse = 1u << 11, AirborneGrounding = 1u << 12,
    AirborneDispositionShift = 13u, AirborneNewFlight = 1u << 17, AirborneProjectileKick = 1u << 18,
    AirborneMeleePrefix = 1u << 19, AirborneUnsupportedKickOrder = 1u << 20, CancelGroundVelocity = 1u << 21;

void AdvanceResidentFlight(uint index, MotionRequest req, ResidentActor previous, bool continued) {
    MotionResult result = (MotionResult)0;
    result.entity = req.entity;
    result.generation = req.generation;
    result.flags = ResidentBodyPassiveUnavailable;
    const bool rootReady = continued && all(isfinite(previous.root)) &&
        all(asuint(previous.lastNativePostMotor) == asuint(req.root));
    const ResidentFlight last = flights[req.residentIndex];
    const bool flightReady = rootReady && last.active != 0u && all(last.simStep == previousStep) &&
        last.entity == req.entity && last.generation == req.generation && last.life == req.life &&
        last.epoch == residentEpoch;
    const bool kick = (req.flags & AirborneImpulse) != 0u;
    const bool newFlight = kick && (req.flags & AirborneNewFlight) != 0u;
    const bool inputReady = rootReady && (newFlight ? !flightReady : flightReady);
    InterlockedAdd(auditWords[0], 1u);
    InterlockedAdd(auditWords[44], 1u);
#if LEGION_RESIDENT_BODY_GPU_START
    // In native order the initial capsule list excluded this actor, even
    // on its landing step. There is no hard-body sweep handoff this step.
    bodySweepStarts[index] = (MotionResult)0;
#endif
    if (!inputReady) {
        results[index] = result;
        InterlockedAdd(auditWords[50], 1u);
        return;
    }
    float3 velocity = newFlight ? float3(0.0f, 0.0f, 0.0f) : last.velocity;
    float remaining = newFlight ? 0.0f : last.remaining;
    bool gpuKick = false;
    bool gpuKickParity = true;
    const bool meleePrefix = (req.flags & AirborneMeleePrefix) != 0u;
    if (kick) {
        float3 added = req.center;
        float duration = req.probeUp;
        if ((req.flags & AirborneUnsupportedKickOrder) != 0u) {
            InterlockedAdd(auditWords[65], 1u);
        } else if ((req.flags & AirborneProjectileKick) != 0u) {
            const ResidentFlightKick pending = flightKickMailbox[req.residentIndex];
            const bool fromPriorProducer = (pending.valid & ResidentFlightKickValid) != 0u &&
                all(pending.simStep == previousStep) && all(pending.visit == visit) && pending.epoch == residentEpoch &&
                pending.entity == req.entity && pending.generation == req.generation && pending.life == req.life;
            if (fromPriorProducer) {
                // Only game evidence is compared with the native row: the
                // actual integrator takes these components from the mailbox.
                gpuKick = true;
                const float3 nativeProjectileKick = float3(req.nativeVelocityBefore, req.direction.x);
                const float nativeProjectileDuration = req.direction.y;
                gpuKickParity = (pending.valid & ~(ResidentFlightKickValid | ResidentFlightKickStarting)) == 0u &&
                    ((pending.valid & ResidentFlightKickStarting) != 0u) == (newFlight && !meleePrefix) &&
                    all(isfinite(pending.kick)) && isfinite(pending.duration) && pending.duration > 0.0f &&
                    all(abs(pending.kick - nativeProjectileKick) <= MotionAuditPositionMetres) &&
                    abs(pending.duration - nativeProjectileDuration) <= MotionAuditPositionMetres &&
                    (!meleePrefix || (all(isfinite(req.move)) && req.move.y > 0.0f));
                const float4 composed = ComposeResidentFlightKick(pending.kick, pending.duration, meleePrefix, req.move);
                added = composed.xyz;
                duration = composed.w;
                InterlockedAdd(auditWords[56], 1u);
                if (!gpuKickParity) InterlockedAdd(auditWords[58], 1u);
                if (meleePrefix) InterlockedAdd(auditWords[63], 1u);
            } else {
                // Keep this row in the existing native-source diagnostic;
                // never report missing, rejected, or stale transactions as GPU starts.
                InterlockedAdd(auditWords[57], 1u);
            }
        }
        velocity = float3(added.x, max(velocity.y, added.y), added.z);
        remaining = max(remaining, duration);
    }
    const float airTime = newFlight ? 0.0f : last.airTime;
    const float groundY = newFlight ? previous.root.y : last.groundY;
    LegionAirborneAdvanceResult moved;
    if (!LegionAirborneAdvance(previous.root, velocity, airTime, remaining, groundY, req.dt, req.snapUp,
            req.probeDown, req.offsetY, req.minNormalY, req.entity, bodyCount, (req.flags & AirborneGrounding) != 0u, moved)) {
        results[index] = result;
        InterlockedAdd(auditWords[51], 1u);
        return;
    }
    const bool exactRoot = all(asuint(moved.root) == asuint(req.reference));
    const bool matched = gpuKickParity && moved.flags == ((req.flags >> AirborneDispositionShift) & 15u) &&
        all(isfinite(req.reference)) && all(abs(moved.root - req.reference) <= MotionAuditPositionMetres) &&
        all(abs(moved.velocity - req.half) <= MotionAuditPositionMetres) &&
        moved.airTime == req.centerOffsetY && moved.remaining == req.travelLimit &&
        abs(moved.groundY - req.snapDown) <= MotionAuditPositionMetres;
    result.root = moved.root;
    result.flags = matched ? MotionAuditMatch : 0u;
    results[index] = result;
    ResidentActor current = previous;
    current.root = moved.root;
    current.lastNativePostMotor = req.reference; // comparison anchor, not source of motion
    current.simStep = step;
    current.pad = 0u;
    current.hasVelocity = 0u; // no ground velocity on the takeoff/landing path
    current.velocity = current.lastNativeVelocity = 0.0f;
    actors[req.residentIndex] = current;
    ResidentFlight next = (ResidentFlight)0;
    next.velocity = moved.velocity;
    next.airTime = moved.airTime;
    next.remaining = moved.remaining;
    next.groundY = moved.groundY;
    next.entity = req.entity;
    next.generation = req.generation;
    next.life = req.life;
    next.epoch = residentEpoch;
    next.simStep = step;
    next.active = moved.remaining > 0.0f ? 1u : 0u;
    flights[req.residentIndex] = next;
    InterlockedAdd(auditWords[4], 1u);
    if (kick) InterlockedAdd(auditWords[45], 1u);
    if (flightReady) InterlockedAdd(auditWords[46], 1u);
    if (matched) InterlockedAdd(auditWords[47], 1u);
    else {
        InterlockedAdd(auditWords[1], 1u);
        InterlockedAdd(auditWords[5], 1u);
    }
    if (exactRoot) InterlockedAdd(auditWords[48], 1u);
    if ((moved.flags & (LegionAirborneLandedContact | LegionAirborneLandedTimeout)) != 0u)
        InterlockedAdd(auditWords[49], 1u);
    if (kick && !newFlight) InterlockedAdd(auditWords[52], 1u);
    if (matched && exactRoot) InterlockedAdd(auditWords[53], 1u);
    if (gpuKick && matched && exactRoot) {
        InterlockedAdd(auditWords[59], 1u);
        if (meleePrefix) InterlockedAdd(auditWords[64], 1u);
    }
    if ((moved.flags & LegionAirborneAcceptedGround) != 0u) InterlockedAdd(auditWords[54], 1u);
    if ((moved.flags & LegionAirborneProbed) != 0u) InterlockedAdd(auditWords[55], 1u);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= requestCount) return;
    const MotionRequest req = requests[id.x];
    const ResidentActor previous = actors[req.residentIndex];
    const bool sameActor = previous.entity == req.entity && previous.epoch == residentEpoch &&
        all(uint2(previous.visitLo, previous.visitHi) == visit);
    const bool sameLife = sameActor && previous.generation == req.generation && previous.life == req.life;
    const bool birthBoundary = previous.pad == ResidentLifecycleBoundary;
    const bool continued = sameLife && all(previous.simStep == previousStep) && (any(previous.simStep != 0u) || birthBoundary);
    if ((req.flags & AirborneMotion) != 0u) {
        AdvanceResidentFlight(id.x, req, previous, continued);
        return;
    }
    // A ground step deliberately does not advance the sidecar's step tag.
    // The next airborne step therefore cannot reuse it, without touching
    // flight memory at all for rows taking the ordinary motor path.
    if ((req.flags & (ResidentBodyPassiveCarry | ResidentStationaryActionHold)) != 0u) {
        MotionResult held = (MotionResult)0;
        held.entity = req.entity;
        held.generation = req.generation;
        held.flags = LegionResidentPassiveCarryFlags(req, previous, continued, held.root);
        const bool carried = (held.flags & ResidentBodyPassiveUnavailable) == 0u;
        if (carried) {
            ResidentActor current = previous;
            current.simStep = step;
            current.pad = 0u;
            current.hasVelocity = 0u; // no new velocity claim from an unchanged position
            actors[req.residentIndex] = current;
        }
        results[id.x] = held;
#if LEGION_RESIDENT_BODY_GPU_START
        MotionResult start = held;
        start.flags = carried ? 1u : 0u;
        bodySweepStarts[id.x] = start;
#endif
        InterlockedAdd(auditWords[0], 1u);
        InterlockedAdd(auditWords[32], 1u);
        if (carried) {
            InterlockedAdd(auditWords[4], 1u);
            InterlockedAdd(auditWords[33], 1u);
            if (birthBoundary) InterlockedAdd(auditWords[37], 1u);
            if (held.flags & ResidentStationaryHoldDisplaced) InterlockedAdd(auditWords[73], 1u);
        }
        else if (!continued) InterlockedAdd(auditWords[38], 1u);
        else InterlockedAdd(auditWords[39], 1u);
        return;
    }
    // This CPU anchor is only a witness of writes outside this solver. It
    // cannot correct or re-seed a continued actor within a sampled run.
    const bool externalWrite = continued && any(previous.lastNativePostMotor != req.root);
    if (birthBoundary && continued && !externalWrite) InterlockedAdd(auditWords[36], 1u);
    const bool integratesVelocity = (req.flags & MotionIntegrateGroundVelocity) != 0u;
    const bool reaction = integratesVelocity && (req.flags & ResidentPrescribedGroundReaction) != 0u;
    const bool cancelVelocity = integratesVelocity && !reaction && (req.flags & CancelGroundVelocity) != 0u;
    const bool continuesVelocity = integratesVelocity && !reaction && !cancelVelocity && continued && previous.hasVelocity != 0u;
    const bool externalVelocity = continuesVelocity && any(previous.lastNativeVelocity != req.nativeVelocityBefore);
    // Contact recovery publishes an explicit action pulse, not a CPU pose fix.
    const precise float2 reactionImpulse = req.reactionDirection * req.reactionSpeed;
    const float2 initialVelocity = reaction ? reactionImpulse :
        (cancelVelocity ? float2(0.0f, 0.0f) : (continuesVelocity ? previous.velocity : req.nativeVelocityBefore));
    const bool reactionInputMatched = !reaction || all(reactionImpulse == req.nativeVelocityBefore);
    const bool cancelInputMatched = !cancelVelocity || all(req.nativeVelocityBefore == 0.0f);
    MotionRequest motor = req;
    if (continued) {
        precise float3 displacementFromPrevious = previous.root - req.root;
        motor.center = req.center + displacementFromPrevious;
        motor.root = previous.root;
    }
#if LEGION_RESIDENT_BODY_GPU_START
    // Publish the root used by this motor, before any vertical probe or
    // displacement. The body phase checks its CPU-start anchor separately;
    // a different actor/step or pre-motor write cannot establish this edge.
    MotionResult start = (MotionResult)0;
    start.root = motor.root;
    start.entity = req.entity;
    start.generation = req.generation;
    // Only a genuine continuation without an intervening native write
    // can establish that a device pose owns the entire swept segment.
    start.flags = continued && !externalWrite ? 1u : 0u;
#endif
    LegionGroundVelocityRequest velocityRequest = (LegionGroundVelocityRequest)0;
    velocityRequest.velocity = initialVelocity;
    velocityRequest.direction = req.direction;
    velocityRequest.desiredSpeed = req.desiredSpeed;
    velocityRequest.acceleration = req.acceleration;
    velocityRequest.braking = req.braking;
    velocityRequest.accelerationScale = req.accelerationScale;
    velocityRequest.brakingScale = req.brakingScale;
    velocityRequest.dt = req.dt;
    velocityRequest.maxTravelDistance = req.travelLimit;
    const LegionGroundVelocityStep velocityStep = PrepareLegionGroundVelocity(velocityRequest);
#if LEGION_RESIDENT_BODY_GPU_START
#if LEGION_MOTOR_ROOT_WITNESS
    if (captureMotorWitness != 0u) {
        // The start binder only reads root/key/flags. These two otherwise-zero
        // words carry the exact post-cap device XZ request before any sweep.
        const float2 move = integratesVelocity ? velocityStep.displacement : req.move;
        start.ownerLo = asuint(move.x);
        start.ownerHi = asuint(move.y);
    }
#endif
    bodySweepStarts[id.x] = start;
#endif
    const MotionSolveResult solved = SolveLegionGroundMotion(motor, bodyCount, velocityStep, initialVelocity);
    MotionResult outMotion = solved.motion;
    const float2 velocity = reaction ? float2(0.0f, 0.0f) : solved.velocity;
    const bool ownerMatched = outMotion.ownerLo == req.expectedOwnerLo && outMotion.ownerHi == req.expectedOwnerHi;
    const bool matched = outMotion.entity == req.entity && outMotion.generation == req.generation &&
        (outMotion.flags & ExpectedMask) == (req.flags & ExpectedMask) &&
        ownerMatched &&
        all(isfinite(outMotion.root)) && all(isfinite(req.reference)) &&
        all(abs(outMotion.root - req.reference) <= MotionAuditPositionMetres);
    const bool velocityMatched = !integratesVelocity ||
        (all(isfinite(velocity)) && all(abs(velocity - req.nativeVelocityAfter) <= 0.00025f));
    if (matched && velocityMatched && reactionInputMatched && cancelInputMatched && !externalWrite && !externalVelocity)
        outMotion.flags |= MotionAuditMatch;
    results[id.x] = outMotion;
    ResidentActor published = (ResidentActor)0;
    published.root = outMotion.root;
    published.entity = req.entity;
    published.generation = req.generation;
    published.life = req.life;
    published.simStep = step;
    published.lastNativePostMotor = req.reference;
    published.visitLo = visit.x;
    published.visitHi = visit.y;
    published.hasVelocity = integratesVelocity ? 1u : 0u;
    published.velocity = velocity;
    published.lastNativeVelocity = req.nativeVelocityAfter;
    published.epoch = residentEpoch;
    actors[req.residentIndex] = published;
    InterlockedAdd(auditWords[0], 1u);
    if (!matched) InterlockedAdd(auditWords[1], 1u);
    if ((outMotion.flags & ExpectedFirstHit) != 0u) InterlockedAdd(auditWords[2], 1u);
    if ((outMotion.flags & ExpectedSupport) != 0u) InterlockedAdd(auditWords[3], 1u);
    if (continued) InterlockedAdd(auditWords[4], 1u);
    if (continued && !matched) InterlockedAdd(auditWords[5], 1u);
    if (externalWrite) InterlockedAdd(auditWords[6], 1u);
    if (!ownerMatched) InterlockedAdd(auditWords[7], 1u);
    if (sameActor && !sameLife) InterlockedAdd(auditWords[8], 1u);
    if (!continued && sameLife) InterlockedAdd(auditWords[9], 1u);
    if ((outMotion.flags & MotionPreSupportAccepted) != 0u) InterlockedAdd(auditWords[10], 1u);
    if ((req.flags & MotionProbeBeforeMove) != 0u && all(req.move == 0.0f)) InterlockedAdd(auditWords[11], 1u);
    if (integratesVelocity) InterlockedAdd(auditWords[12], 1u);
    if (continuesVelocity) InterlockedAdd(auditWords[13], 1u);
    if (!velocityMatched) InterlockedAdd(auditWords[14], 1u);
    if (externalVelocity) InterlockedAdd(auditWords[15], 1u);
    if (reaction) {
        InterlockedAdd(auditWords[41], 1u);
        if (!reactionInputMatched) InterlockedAdd(auditWords[42], 1u);
        if (matched && velocityMatched && reactionInputMatched && !externalWrite) InterlockedAdd(auditWords[43], 1u);
    }
    if (cancelVelocity) {
        InterlockedAdd(auditWords[60], 1u);
        if (!cancelInputMatched) InterlockedAdd(auditWords[61], 1u);
        if ((outMotion.flags & MotionAuditMatch) != 0u) InterlockedAdd(auditWords[62], 1u);
    }
}

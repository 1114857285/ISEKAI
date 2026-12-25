#include "legion_device_motion_common.hlsli"
#include "legion_device_combat_formation.hlsli"
#define LEGION_AIRBORNE_EXPORTED_FLAT_GROUND
#include "legion_resident_airborne_math.hlsli"

// EcsWorld::StableUnitHash01. Stagger probes by stable entity, not GPU lane.
float DeviceProbeHash(uint actor, uint salt) {
    uint x = actor ^ (salt * 0x9e3779b9u);
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    x ^= x >> 16u;
    return float(x & 0xffffu) / 65535.0f;
}

// Scene's default soldier gait cycle: measure the actually accepted distance.
// A short shove or a long knockback must not spin the legs through a full cycle.
float DeviceAdvanceGait(float phase, float distance, float elapsed) {
    const float walkDistance = 1.3219124f, runDistance = 2.9986506f;
    const float walkDuration = 1.2f, runDuration = 0.8666666f;
    const float walkSpeed = walkDistance / walkDuration * 1.08f;
    const float runSpeed = runDistance / runDuration * 0.88f;
    const float run = saturate((distance / elapsed - walkSpeed) / (runSpeed - walkSpeed));
    const float cycle = lerp(walkDistance, runDistance, run);
    const float period = lerp(walkDuration, runDuration, run);
    const float advance = distance <= MotionMinTravel || distance > 2.5f
        ? elapsed * (1.20f / 6.28318530f) : min(distance / cycle, elapsed * 1.18f / period);
    return frac(phase + advance);
}

// Independent of the launch reaction: a collapsed floor supplies no impulse.
static const uint DeviceSiegeFalling = 1u << 28;

void DeviceAdvanceFlight(uint index, LegionUnit actor) {
    const bool falling = SiegeWorld(worldCount) && (actor.stateFlags & DeviceSiegeFalling) != 0u;
    if (falling) {
        // Carry only existing horizontal momentum. A dead body or a soldier
        // meeting the side of the breach drops vertically, without a shove.
        float2 move=actor.airVelocity.xz*dt;
        if (actor.hp<=0.f) actor.airVelocity.xz=0.f;
        else if (MotionLength(move)>MotionMinTravel) {
            MotionContact wall=MotionSweep(actor.root+float3(0,actor.centerOffset,0),
                actor.halfExtent,move,actor.id,worldCount);
            // Resolve horizontal motion before gravity. If the next column
            // already rises through our feet (ramp or edge), drop on this
            // side instead of starting the downward cast inside the slab.
            float y,ny;
            float3 ahead=actor.root+float3(move.x,.38f,move.y);
            if (wall.hit || (SiegeFloor(ahead,.38f,actor.id,0u,y,ny) && y>actor.root.y+.001f))
                actor.airVelocity.xz=0.f;
        }
    }
    const float phase = DeviceProbeHash(actor.id, 0x4c41554eu) * (1.0f / 15.0f);
    LegionAirborneAdvanceResult flight;
    // Field launches retain their native probe cadence; a mutable castle
    // instead tests the actual descent on each fixed physics step.
    if (!LegionAirborneAdvance(actor.root, actor.airVelocity, actor.airTime,
        actor.airRemaining, actor.groundY, dt, exp(-0.58f * dt), phase,
        actor.offsetY, actor.minNormalY, actor.id, worldCount, true, flight)) return;
    const bool landed = (flight.flags & (LegionAirborneLandedContact | LegionAirborneLandedTimeout)) != 0u;
    units[index].root = flight.root;
    units[index].velocity = 0.0f;
    units[index].airVelocity = flight.velocity;
    units[index].airTime = flight.airTime;
    units[index].airRemaining = flight.remaining;
    units[index].groundY = flight.groundY;
    units[index].grounded = landed ? 1.0f : 0.0f;
    units[index].reactionTime = 0.0f;
    units[index].landingTime = landed ? (actor.hp > 0.0f ? 0.55f : 0.72f) : 0.0f;
    if (actor.hp > 0.0f) {
        units[index].stun = max(actor.stun, landed ? 0.30f : 0.12f);
        units[index].action = 12u; // EcsCombatActionId::HitReact
        units[index].actionDuration = landed ? 0.30f : max(actor.actionDuration, flight.remaining + 0.22f);
        if (landed) units[index].actionTime = 0.0f;
    } else if (landed && !falling) {
        units[index].deadTime = 0.0f;
    }
}

[numthreads(64,1,1)]
void main(uint index : SV_DispatchThreadID) {
    if (index >= unitCount || !(dt > 0.0f)) return;
    LegionUnit actor = units[index];
    if ((actor.stateFlags & (DeviceMotionPlayer|0x10000u)) != 0u) return;
    units[index].startRoot = actor.root;
    const bool siege=SiegeWorld(worldCount);
    [branch] if (siege && actor.airRemaining<=0.f) {
        // Like the native castle motor, constrain ordinary steps to +.38/-.42.
        // Recheck the START even for idle or dead rows: an unsupported start
        // falls, whereas walking off a still-supported edge remains forbidden.
        actor.stateFlags&=~DeviceSiegeFalling;
        float y,ny,top;
        bool support=SiegeFloor(actor.root+float3(0,.38f,0),.8f,actor.id,0u,y,ny)
            && ny>=actor.minNormalY && y-actor.root.y<=.38f && y-actor.root.y>=-.42f;
        if (!support || y<actor.root.y-.001f) {
            // Maintain an existing landing on rubble, never step up a wall.
            bool blocked=SiegeBlockerTop(actor.root.xz,actor.root.y,support?y:actor.root.y,actor.id,top);
            if (blocked && (!support || top>y)) { y=top; support=true; }
        }
        if (support) {
            if (abs(y-actor.root.y)>.001f) actor.root.y=y;
            units[index].root.y=actor.root.y;
            units[index].groundY=actor.root.y;
            units[index].grounded=1.f;
        } else {
            actor.stateFlags|=DeviceSiegeFalling;
            actor.airVelocity=float3(actor.velocity.x,0.f,actor.velocity.y);
            actor.airTime=0.f;
            actor.airRemaining=dt; // remains positive until actual contact
        }
    }
    const bool airborne = actor.airRemaining > 0.0f;
    units[index].stateFlags = (actor.stateFlags & ~DeviceMotionStartedAirborne) |
        (airborne ? DeviceMotionStartedAirborne : 0u);
    if (airborne) {
        DeviceAdvanceFlight(index, actor);
        return;
    }
    units[index].landingTime = max(0.0f, actor.landingTime - dt);
    // A supported corpse does not walk; a lost support was handled above.
    if (actor.hp <= 0.0f || actor.reviveTime > 0.0f) {
        units[index].velocity = 0.0f;
        units[index].reactionTime = 0.0f;
        return;
    }

    const bool reacting = actor.reactionTime > 0.0f;
    const bool authoredMove = (actor.combatFlags & 0x1000u) != 0u;
    const bool prescribed = reacting || authoredMove;
    const bool charging = !prescribed && (actor.combatFlags & ChargeTravel) != 0u;
    const bool lunging = !prescribed && (actor.combatFlags & LungeTravel) != 0u;
    const bool forceSupport = reacting || charging || lunging || SiegeWorld(worldCount);
    // A prescribed reaction consumes the remaining travel even on wall contact;
    // it is not a persistent motor impulse after the action ends.
    // The attack clock was already advanced in Actions. A fresh hit resets
    // actionTime to zero; hit-stop may consume all or part of its first tick.
    const float reactionDelta = actor.action == 12u ? min(dt, actor.actionTime) : dt;
    const float activeSeconds = reacting ? min(max(0.0f, reactionDelta), actor.reactionTime) : dt;
    const float speed = reacting ? actor.reactionSpeed * activeSeconds / dt : actor.desiredSpeed;
    const float2 intent = reacting ? actor.reaction : actor.direction;
    LegionGroundVelocityRequest motor;
    motor.direction = LegionRequestedGroundDirection(intent, actor.facing, speed);
    motor.desiredSpeed = speed;
    motor.velocity = prescribed ? motor.direction * speed : actor.velocity;
    motor.acceleration = actor.acceleration;
    motor.braking = actor.braking;
    motor.accelerationScale = charging ? 4.8f : lunging ? 7.5f : 1.0f;
    motor.brakingScale = charging ? 2.2f : lunging ? 3.2f : 1.0f;
    motor.dt = dt;
    motor.maxTravelDistance = reacting ? max(0.0f, actor.reactionSpeed * activeSeconds) : actor.travelLimit;
    const LegionGroundVelocityStep velocityStep = PrepareLegionGroundVelocity(motor);

    // Keep the ordinary prelude even for stationary actors. The second probe
    // runs only after real displacement; reactions and elite mobility force it.
    const float remaining = actor.probeTimer - dt;
    const bool prelude = !siege && !reacting && (actor.probeInterval <= 0.0f || remaining <= 0.0f);
    if (!siege && !reacting) {
        units[index].probeTimer = prelude ? max(0.0f, actor.probeInterval) *
            (0.75f + DeviceProbeHash(actor.id, 17u) * 0.50f) : remaining;
    }
    MotionRequest request = (MotionRequest)0;
    request.root = actor.root;
    request.entity = actor.id;
    request.generation = actor.generation;
    request.half = actor.halfExtent;
    request.centerOffsetY = actor.centerOffset;
    request.center = actor.root + float3(0.0f, actor.centerOffset, 0.0f);
    request.probeUp = actor.probeUp;
    request.probeDown = actor.probeDown;
    request.snapUp = actor.snapUp;
    request.snapDown = actor.snapDown;
    request.minNormalY = actor.minNormalY;
    request.offsetY = actor.offsetY;
    request.travelLimit = motor.maxTravelDistance;
    request.flags = MotionIntegrateGroundVelocity |
        (prelude ? MotionProbeBeforeMove : 0u) | (prelude || forceSupport ? MotionProbeSupport : 0u);
    const MotionSolveResult solved = SolveLegionGroundMotion(request, worldCount, velocityStep, motor.velocity);
    const float3 root = solved.motion.root;
    units[index].root = root;
    units[index].velocity = prescribed ? 0.0f : solved.velocity;
    if (reacting) units[index].reactionTime = max(0.0f, actor.reactionTime - activeSeconds);
    const float travelled = MotionLength(root.xz - actor.root.xz);
    if (prelude || (forceSupport && travelled > MotionMinTravel)) {
        const uint accepted = travelled > MotionMinTravel ? MotionSupportAccepted : MotionPreSupportAccepted;
        const bool supported = (solved.motion.flags & accepted) != 0u;
        units[index].grounded = supported ? 1.0f : 0.0f;
        if (supported) units[index].groundY = root.y;
    }
    if (!prescribed) units[index].phase = DeviceAdvanceGait(actor.phase, travelled, dt);
}

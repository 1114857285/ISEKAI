// Same live world colliders / support / velocity and sweep as the resident motor.
// No reference pose is read. Only independent ordinary walking intents are sent.
#include "legion_resident_motion_math.hlsli"
cbuffer Batch : register(b0) { uint count; uint epoch; uint bodyCount; };
StructuredBuffer<MotionRequest> requests : register(t0);
struct Commit {
    MotionResult motion;
    float2 velocity; uint epoch; float travel;
};
RWStructuredBuffer<Commit> commits : register(u0);

[numthreads(64,1,1)]
void main(uint i : SV_DispatchThreadID) {
    if (i >= count) return;
    MotionRequest q = requests[i];
    LegionGroundVelocityRequest v;
    v.velocity = q.nativeVelocityBefore;
    v.direction = q.direction;
    v.desiredSpeed = q.desiredSpeed;
    v.acceleration = q.acceleration;
    v.braking = q.braking;
    v.accelerationScale = q.accelerationScale;
    v.brakingScale = q.brakingScale;
    v.dt = q.dt;
    v.maxTravelDistance = q.travelLimit;
    LegionGroundVelocityStep step = PrepareLegionGroundVelocity(v);
    MotionSolveResult result = SolveLegionGroundMotion(q, bodyCount, step, v.velocity);
    Commit c;
    c.motion = result.motion;
    c.velocity = result.velocity;
    c.epoch = epoch;
    c.travel = step.displacementLength;
    commits[i] = c;
}

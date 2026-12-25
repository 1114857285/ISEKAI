#ifndef ISEKAI_LEGION_RESIDENT_ACTOR_STATE_HLSLI
#define ISEKAI_LEGION_RESIDENT_ACTOR_STATE_HLSLI

static const uint ResidentBodyPassiveCarry = 1u << 8;
static const uint ResidentPrescribedGroundReaction = 1u << 9;
static const uint ResidentStationaryActionHold = 1u << 22;
static const uint ResidentBodyPassiveUnavailable = 1u << 29;
static const uint ResidentStationaryHoldDisplaced = 1u << 30; // continued, never an exact match
static const uint ResidentMotionAuditMatch = 1u << 31;
static const uint ResidentLifecycleBoundary = 1u; // resident pad at the actual birth step, may be step zero

struct MotionRequest {
    float3 center; uint entity;
    float3 root; uint generation;
    float3 half; uint flags;
    float2 move; float probeUp; float probeDown;
    float offsetY; float snapUp; float snapDown; float minNormalY;
    float3 reference; uint expectedOwnerLo;
    uint expectedOwnerHi; uint residentIndex; uint life; float centerOffsetY;
    float2 nativeVelocityBefore; float2 direction;
    float desiredSpeed; float acceleration; float braking; float dt;
    float accelerationScale; float brakingScale; float travelLimit; float reactionSpeed;
    float2 nativeVelocityAfter; float2 reactionDirection;
};

struct MotionResult {
    float3 root; uint entity;
    uint generation; uint flags; uint ownerLo; uint ownerHi;
};

// Living GPU state for this visit and committed step. Body resolution advances
// root/lastNativePostMotor to the post-contact boundary without reseeding.
struct ResidentActor {
    float3 root; uint entity;
    uint generation; uint life; uint2 simStep;
    float3 lastNativePostMotor; uint visitLo;
    uint visitHi; uint hasVelocity; float2 velocity;
    float2 lastNativeVelocity; uint epoch; uint pad;
};

// Continuity and parity are separate. A certified no-displacement action can
// retain an already displaced GPU root, never substitute its CPU witness.
bool LegionResidentFiniteHoldRoot(float3 root) {
    return all((asuint(root) & 0x7f800000u) != 0x7f800000u);
}
uint LegionResidentPassiveCarryFlags(MotionRequest request, ResidentActor previous, bool adjacent,
    out float3 heldRoot) {
    heldRoot = 0.0f;
    const bool action = (request.flags & ResidentStationaryActionHold) != 0u;
    if (!adjacent || !LegionResidentFiniteHoldRoot(previous.root) ||
        any(asuint(previous.lastNativePostMotor) != asuint(request.root)))
        return ResidentBodyPassiveUnavailable;
    if (action && (request.flags != ResidentStationaryActionHold || !LegionResidentFiniteHoldRoot(request.root) ||
        any(asuint(request.reference) != asuint(request.root))))
        return ResidentBodyPassiveUnavailable;
    const bool exact = all(asuint(previous.root) == asuint(request.root));
    if (!exact && !action) return ResidentBodyPassiveUnavailable;
    heldRoot = previous.root;
    return exact ? ResidentMotionAuditMatch : ResidentStationaryHoldDisplaced;
}

#endif

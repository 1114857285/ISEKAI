#ifndef ISEKAI_LEGION_RESIDENT_FLIGHT_KICK_HLSLI
#define ISEKAI_LEGION_RESIDENT_FLIGHT_KICK_HLSLI

// 64 bytes per resident slot. Payload is an ordered reduction of authored
// impulses only: no native position, cached ground, age, or output velocity.
static const uint ResidentFlightKickValid = 1u;
static const uint ResidentFlightKickStarting = 2u;
struct ResidentFlightKick {
    float3 kick; float duration;
    uint entity; uint generation; uint life; uint epoch;
    uint2 simStep; uint2 visit;
    uint valid; uint pad0; uint pad1; uint pad2;
};

// Native phases are melee, then projectile. The last phase owns XZ; neither
// phase can lower a prior vertical kick or shorten its flight budget.
float4 ComposeResidentFlightKick(float3 projectileKick, float projectileDuration, bool hasMeleePrefix, float2 meleeVerticalDuration) {
    return float4(projectileKick.x, hasMeleePrefix ? max(projectileKick.y, meleeVerticalDuration.x) : projectileKick.y,
        projectileKick.z, hasMeleePrefix ? max(projectileDuration, meleeVerticalDuration.y) : projectileDuration);
}
#endif

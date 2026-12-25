#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_GUARD_MATH
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_GUARD_MATH

#include "legion_resident_projectile_guard_abi.hlsli"

// CharacterShieldDefense.h::IsFrontal. Native facing is the transformed +Z,
// incomingXZ is the NEGATIVE native velocityDirection, not a vector to the
// enemy or to the body. Its native hypot lengths are geometry input only.
bool LegionProjectileGuardFrontal(float2 facingXZ, float2 incomingXZ, float facingLength, float incomingLength) {
    if (!isfinite(facingLength) || !isfinite(incomingLength) ||
        !(facingLength > 1.e-5f) || !(incomingLength > 1.e-5f)) return false;
    const precise float2 forward = facingXZ / facingLength;
    const precise float2 source = incomingXZ / incomingLength;
    const precise float x = forward.x * source.x;
    const precise float z = forward.y * source.y;
    const precise float cosine = x + z;
    return cosine >= 0.5735764f;
}

bool LegionProjectileGuardLocal(ProjectileGuardPlate plate, float3 residentRoot, float3 position,
    out float3 local) {
    // Same-orientation socket bound to the current root. Shift the query by
    // the root's world translation BEFORE the inverse transform. With an
    // identical native root, do not introduce even a redundant coordinate op.
    const precise float3 rootDelta = residentRoot - plate.capturedRoot;
    const precise float3 p = all(asuint(residentRoot) == asuint(plate.capturedRoot)) ? position : position - rootDelta;
    // DirectXMath XMVector3TransformCoord under current x64 Release SSE path:
    // ((((z*row2)+row3)+(y*row1))+(x*row0)) / w. No transpose or float3x3.
    const precise float4 z = p.z * plate.worldToSocket[2];
    const precise float4 y = p.y * plate.worldToSocket[1];
    const precise float4 x = p.x * plate.worldToSocket[0];
    const precise float4 zy = (z + plate.worldToSocket[3]) + y;
    const precise float4 xyzw = zy + x;
    local = 0.f;
    if (!all(isfinite(xyzw)) || xyzw.w == 0.f) return false;
    const precise float3 divided = xyzw.xyz / xyzw.w;
    local = divided;
    return all(isfinite(local));
}

bool LegionProjectileGuardSlab(float origin, float direction, float halfExtent, inout float first, inout float last) {
    if (abs(direction) < 1.e-7f) return abs(origin) <= halfExtent;
    const precise float a = (-halfExtent - origin) / direction;
    const precise float b = (halfExtent - origin) / direction;
    const precise float nearT = a > b ? b : a;
    const precise float farT = a > b ? a : b;
    if (nearT > first) first = nearT;
    if (farT < last) last = farT;
    return first <= last;
}

bool LegionProjectileGuardSweepLocal(float3 start, float3 end, float localRadius, uint shape, out float hitT) {
    hitT = 1.f;
    if (!all(isfinite(start)) || !all(isfinite(end)) || !isfinite(localRadius) || localRadius < 0.f || shape > ProjectileGuardTimber) return false;
    const precise float allowedZ = start.z - 1.e-6f;
    if (end.z >= allowedZ) return false;
    const float3 guardCenter = shape == ProjectileGuardTimber ? float3(0.f, .05f, .02f) : float3(0.f, .03f, .02f);
    const float3 guardHalf = shape == ProjectileGuardTimber ? float3(.45f, .51f, .29f) : float3(.54f, .59f, .32f);
    const precise float3 origin = start - guardCenter;
    const precise float3 direction = end - start;
    const precise float3 halfExtent = guardHalf + localRadius;
    if (origin.z < -halfExtent.z) return false;
    precise float first = 0.f;
    precise float last = 1.f;
    // Preserve X, then Y, then Z and native direct division (unlike body slabs).
    if (!LegionProjectileGuardSlab(origin.x, direction.x, halfExtent.x, first, last)) return false;
    if (!LegionProjectileGuardSlab(origin.y, direction.y, halfExtent.y, first, last)) return false;
    if (!LegionProjectileGuardSlab(origin.z, direction.z, halfExtent.z, first, last)) return false;
    hitT = first;
    return true;
}

// Call only for a positive geometric guard sample. Its cutoff is the same
// actor's accessible body if it is earlier, otherwise the previous candidate
// or world. Equal and epsilon-near contacts do NOT steal the earlier hit.
bool LegionProjectileGuardFirst(float hitT, float bodyOrEarlierT) {
    const precise float withEpsilon = hitT + 1.e-5f;
    return withEpsilon < bodyOrEarlierT;
}

float3 LegionProjectileGuardProbe(float3 start, float3 end, float travelMeters, float hitT) {
    const precise float minProbeT = min(1.f, .001f / travelMeters);
    const precise float probeT = max(hitT, minProbeT);
    const precise float3 delta = end - start;
    const precise float3 displacement = delta * probeT;
    const precise float3 probe = start + displacement;
    return probe;
}

// Identity/life/raised-shield admission is checked against the current job
// outside this helper. Hit returns geometry only; the caller still needs the
// separate original filter's origin-to-probe cover check (and native tie
// cutoff). No visual plate anchor, shield damage or gameplay actions here.
uint LegionProjectileGuardSample(ProjectileGuardPlate plate, float3 residentRoot,
    float3 start, float3 end, float rawRadius, float travelMeters, out float hitT, out float3 probePoint) {
    hitT = 1.f;
    probePoint = 0.f;
    if (plate.flags != ProjectileGuardPlateReady || plate.shape > ProjectileGuardTimber || !all(isfinite(residentRoot)) ||
        !all(isfinite(plate.capturedRoot)) || !all(isfinite(start)) || !all(isfinite(end)) ||
        !all(isfinite(plate.facingXZ)) || !all(isfinite(plate.incomingXZ)) || !isfinite(travelMeters) || travelMeters < 0.f ||
        !isfinite(rawRadius) || !isfinite(plate.scale) || !(plate.scale > 0.f)) return ProjectileGuardUnavailable;
    if (!(travelMeters > 1.e-5f) || !LegionProjectileGuardFrontal(plate.facingXZ, plate.incomingXZ, plate.facingLength, plate.incomingLength))
        return ProjectileGuardMiss;

    float3 localStart, localEnd;
    if (!LegionProjectileGuardLocal(plate, residentRoot, start, localStart) ||
        !LegionProjectileGuardLocal(plate, residentRoot, end, localEnd)) return ProjectileGuardUnavailable;
    const precise float localRadius = min(max(0.01f, rawRadius), .025f) / plate.scale;
    if (!isfinite(localRadius)) return ProjectileGuardUnavailable;
    if (!LegionProjectileGuardSweepLocal(localStart, localEnd, localRadius, plate.shape, hitT)) return ProjectileGuardMiss;
    probePoint = LegionProjectileGuardProbe(start, end, travelMeters, hitT);
    return all(isfinite(probePoint)) ? ProjectileGuardHit : ProjectileGuardUnavailable;
}

#endif

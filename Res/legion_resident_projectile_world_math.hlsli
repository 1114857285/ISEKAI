#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_WORLD_MATH
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_WORLD_MATH

float LegionWorldLengthSq(float3 v) {
    const precise float xx = v.x * v.x;
    const precise float yy = v.y * v.y;
    const precise float zz = v.z * v.z;
    const precise float sum = (xx + yy) + zz;
    return sum;
}

float3 LegionWorldNormalizeOr(float3 direction, float3 fallback) {
    const precise float lengthSq = LegionWorldLengthSq(direction);
    if ((asuint(lengthSq) & 0x7f800000u) == 0x7f800000u || lengthSq <= 1.e-8f) return fallback;
    const precise float inv = 1.f / sqrt(lengthSq);
    const precise float3 unit = direction * inv;
    return unit;
}

float3 LegionWorldRayDirection(float3 direction) {
    return direction.x == 0.f && direction.y == -1.f && direction.z == 0.f ? direction :
        LegionWorldNormalizeOr(direction, float3(0.f, -1.f, 0.f));
}

float3 LegionWorldRayPoint(float3 origin, float3 direction, float distance) {
    const precise float3 scaled = direction * distance;
    const precise float3 position = origin + scaled;
    return position;
}

bool LegionWorldRayBoxAxis(float origin, float direction, float low, float high, float3 axis,
    inout float nearDistance, inout float farDistance, inout float3 normal) {
    if (abs(direction) < 1.e-6f) return origin >= low && origin <= high;
    const precise float inv = 1.f / direction;
    const precise float a = (low - origin) * inv;
    const precise float b = (high - origin) * inv;
    const precise float nearT = a > b ? b : a;
    const precise float farT = a > b ? a : b;
    if (nearT > nearDistance) {
        nearDistance = nearT;
        const float side = inv >= 0.f ? -1.f : 1.f;
        normal = float3(axis.x != 0.f ? side : 0.f, axis.y != 0.f ? side : 0.f, axis.z != 0.f ? side : 0.f);
    }
    farDistance = min(farDistance, farT);
    return nearDistance <= farDistance;
}

// KinematicFallback RaycastAabb uses metres with a strict <1e-6 parallel
// threshold (the projectile BODY slab instead uses <= on segment fractions).
// Keep first entered face on exact edge/corner ties and inside hits at t=0.
bool LegionWorldRayBox(float3 origin, float3 direction, float range, float3 center, float3 half,
    out float distance, out float3 normal) {
    distance = 0.f;
    normal = 0.f;
    const precise float3 low = center - half;
    const precise float3 high = center + half;
    precise float nearDistance = 0.f;
    precise float farDistance = range;
    if (!LegionWorldRayBoxAxis(origin.x, direction.x, low.x, high.x, float3(1.f, 0.f, 0.f), nearDistance, farDistance, normal)) return false;
    if (!LegionWorldRayBoxAxis(origin.y, direction.y, low.y, high.y, float3(0.f, 1.f, 0.f), nearDistance, farDistance, normal)) return false;
    if (!LegionWorldRayBoxAxis(origin.z, direction.z, low.z, high.z, float3(0.f, 0.f, 1.f), nearDistance, farDistance, normal)) return false;
    if (nearDistance < 0.f || nearDistance > range) return false;
    if (all(normal == 0.f)) normal = LegionWorldNormalizeOr(-direction, float3(0.f, 1.f, 0.f));
    distance = nearDistance;
    return true;
}

bool LegionWorldInZeroTerrain(float3 position, float2 originXZ, float spacing, uint sampleCount) {
    const precise float2 local = position.xz - originXZ;
    const precise float2 grid = local / spacing;
    return all(grid >= 0.f) && all(grid <= (float)(sampleCount - 1u));
}

// Faithful original flat terrain specialization: native raw samples +0 and
// origin.y +0; nonoriented, no fallback-character heightfield interpolation.
// Do not intersect an analytic plane. Native first trusts a sampled ±2 mm
// band or a positive→nonpositive valid pair, then bisects eight times.
bool LegionWorldRayZeroTerrain(float3 origin, float3 direction, float range, float2 originXZ,
    float spacing, uint sampleCount, out float distance, out float3 position, out float3 normal) {
    distance = 0.f;
    position = 0.f;
    normal = 0.f;
    if (!(range > 0.f)) return false;
    const float3 dir = LegionWorldRayDirection(direction); // RaycastTerrain normalizes again
    const precise float stepsFloat = range / max(spacing, .25f);
    const uint steps = min(256u, max(16u, (uint)stepsFloat + 1u));
    float previousT = 0.f;
    float previousDiff = 0.f;
    bool previousValid = false;
#ifdef ISEKAI_LEGION_WORLD_TERRAIN_LITERAL_CASE
    // The offline fixture uses ranges whose native step count is 16. Keep
    // that static loop identical so FXC can prove its result without dispatch.
    if (steps != 16u) return false;
    [unroll]
    for (uint i = 0u; i <= 16u; ++i) {
#else
    [loop]
    for (uint i = 0u; i <= steps; ++i) {
#endif
        const precise float scaledT = range * (float)i;
        const precise float t = scaledT / (float)steps;
        const float3 p = LegionWorldRayPoint(origin, dir, t);
        if (!LegionWorldInZeroTerrain(p, originXZ, spacing, sampleCount)) {
            previousValid = false;
            continue;
        }
        const float diff = p.y;
        if (abs(diff) <= .002f || (previousValid && previousDiff > 0.f && diff <= 0.f)) {
            precise float lo = previousValid ? previousT : t;
            precise float hi = t;
#ifdef ISEKAI_LEGION_WORLD_TERRAIN_LITERAL_CASE
            [unroll]
#else
            [loop]
#endif
            for (uint refine = 0u; refine != 8u; ++refine) {
                const precise float mid = (lo + hi) * .5f;
                const float3 mp = LegionWorldRayPoint(origin, dir, mid);
                if (!LegionWorldInZeroTerrain(mp, originXZ, spacing, sampleCount) || mp.y > 0.f) lo = mid;
                else hi = mid;
            }
            const precise float finalT = (lo + hi) * .5f;
            position = LegionWorldRayPoint(origin, dir, finalT);
            if (LegionWorldInZeroTerrain(position, originXZ, spacing, sampleCount)) position.y = 0.f;
            const precise float normalY = 2.f * max(spacing, .001f);
            normal = LegionWorldNormalizeOr(float3(-0.f, normalY, -0.f), float3(0.f, 1.f, 0.f));
            distance = finalT;
            return true;
        }
        previousT = t;
        previousDiff = diff;
        previousValid = true;
    }
    return false;
}

#endif

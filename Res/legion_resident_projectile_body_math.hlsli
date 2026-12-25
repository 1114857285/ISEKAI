#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_BODY_MATH
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_BODY_MATH

// EcsWorld::UpdateCombatProjectiles uses radius-expanded AABB slabs, not the
// character motor capsule, an oriented box, or a rounded sphere-vs-AABB corner.
// Preserve X/Y/Z visitation, ±1e-6 parallel threshold, face inclusivity, and
// separate reciprocal/multiply (not a division of the whole numerator).
bool LegionProjectileBodySample(float3 start, float3 end, float3 center, float3 half, float radius, out float t) {
    t = 0.f;
    precise float3 direction = end - start;
    precise float3 expanded = half + max(0.01f, radius);
    precise float3 boxMin = center - expanded;
    precise float3 boxMax = center + expanded;
    precise float lower = 0.f;
    precise float upper = 1.f;
    // The production shader retains a loop (FXC /O3 optimizer convergence).
    // The standalone compile-time fixture unrolls constant inputs to literals.
#ifdef ISEKAI_LEGION_PROJECTILE_BODY_LITERAL_CASES
    [unroll]
#else
    [loop]
#endif
    for (uint axis = 0u; axis != 3u; ++axis) {
        if (abs(direction[axis]) <= 1.e-6f) {
            if (start[axis] < boxMin[axis] || start[axis] > boxMax[axis]) return false;
            continue;
        }
        precise float inverseDirection = 1.f / direction[axis];
        precise float nearT = (boxMin[axis] - start[axis]) * inverseDirection;
        precise float farT = (boxMax[axis] - start[axis]) * inverseDirection;
        if (nearT > farT) {
            const float swapT = nearT;
            nearT = farT;
            farT = swapT;
        }
        lower = max(lower, nearT);
        upper = min(upper, farT);
        if (lower > upper) return false;
    }
    t = lower;
    return t >= 0.f && t <= 1.f;
}

#endif

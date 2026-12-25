#ifndef ISEKAI_LEGION_RESIDENT_AIRBORNE_MATH_HLSLI
#define ISEKAI_LEGION_RESIDENT_AIRBORNE_MATH_HLSLI

// Included after legion_resident_motion_math.hlsli. Native reference:
// EcsWorld::UpdateSimpleEnemyCombat airborne branch and the finalized
// KinematicFallback downward-ray domain. No reference pose/hit is an input.
static const uint LegionAirborneProbed = 1u, LegionAirborneAcceptedGround = 2u,
    LegionAirborneLandedContact = 4u, LegionAirborneLandedTimeout = 8u;

struct LegionAirborneAdvanceResult {
    float3 root;
    float3 velocity;
    float airTime;
    float remaining;
    float groundY;
    uint flags;
};

bool LegionAirborneBoxRay(float3 origin, float range, float3 low, float3 high, out float distance) {
    distance = 0.0f;
    // Downward unit ray: native parallel slabs are inclusive; an origin
    // inside a body yields t=0 (its own Y), not an intersection behind it.
    if (origin.x < low.x || origin.x > high.x || origin.z < low.z || origin.z > high.z) return false;
    const precise float farT = origin.y - low.y;
    const precise float nearT = origin.y - high.y;
    distance = nearT > 0.0f ? nearT : 0.0f;
    return distance <= min(farT, range);
}

float LegionAirborneGridCoordinate(float coordinate, float origin, float spacing) {
    const precise float delta = coordinate - origin;
    return delta < 0.0f ? -LegionMotorDivide(-delta, spacing) : LegionMotorDivide(delta, spacing);
}

bool LegionAirborneZeroTerrainRay(float3 origin, float range, float2 terrainOrigin, float spacing, uint count,
    out float distance, out float normalY) {
    distance = 0.0f;
    normalY = 0.0f;
    const float gx = LegionAirborneGridCoordinate(origin.x, terrainOrigin.x, spacing);
    const float gz = LegionAirborneGridCoordinate(origin.z, terrainOrigin.y, spacing);
    const float last = float(count - 1u);
    if (gx < 0.0f || gx > last || gz < 0.0f || gz > last) return false;

    // Exact-down keeps XZ fixed at every native sample. Preserve the real
    // tolerance and bisection distance (a coplanar box can beat this ray, or
    // lose to it); do not replace the sampled ray with an analytic plane.
    const uint steps = min(256u, max(16u, (uint)LegionMotorDivide(range, max(spacing, 0.25f)) + 1u));
    float previousT = 0.0f;
    float previousDiff = 0.0f;
    [loop]
    for (uint i = 0u; i <= steps; ++i) {
        const precise float scaledT = range * float(i);
        const precise float t = steps == 16u ? scaledT * 0.0625f : LegionMotorDivide(scaledT, float(steps));
        const precise float diff = origin.y - t;
        if (abs(diff) <= 0.002f || (i != 0u && previousDiff > 0.0f && diff <= 0.0f)) {
            precise float lo = i != 0u ? previousT : t;
            precise float hi = t;
            [unroll]
            for (uint refine = 0u; refine < 8u; ++refine) {
                const precise float mid = (lo + hi) * 0.5f;
                const precise float sampleY = origin.y - mid;
                if (sampleY > 0.0f) lo = mid;
                else hi = mid;
            }
            const precise float finalT = (lo + hi) * 0.5f;
            distance = finalT;
            // Native legacy zero grid has zero neighboring heights, even at
            // the boundary. Compute its normalized Y with native FP32 rules.
            const precise float vertical = 2.0f * max(spacing, 0.001f);
            const precise float square = vertical * vertical;
            if (!isfinite(square) || square <= 1.0e-8f) normalY = 1.0f;
            else {
                const precise float inv = LegionMotorDivide(1.0f, LegionRoundedMotorSqrt(square));
                const precise float y = vertical * inv;
                normalY = y;
            }
            return true;
        }
        previousT = t;
        previousDiff = diff;
    }
    return false;
}

bool LegionAirborneGroundProbe(float3 origin, uint actor, uint bodyCount,
    out bool hit, out float groundY, out float normalY) {
    hit = false;
    groundY = normalY = 0.0f;
#ifdef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
    [branch] if (SiegeWorld(bodyCount)) {
        hit=SiegeFloor(origin,14.f,actor,0u,groundY,normalY);
        return true;
    }
#endif
    // The direct root SRV does not supply a descriptor range. Record's
    // current-world proof and 512-row owner allocation establish this bound.
    if (!bodyCount || bodyCount > 512u) return false;
    const float range = 14.0f;
    float best = MotionFloatMax;
    bool sawTerrain = false;
    [loop]
    for (uint i = 0u; i < bodyCount; ++i) {
        const MotionBody body = motionBodies[i];
        if (body.role > 2u || (sawTerrain && body.role != 2u)) return false;
        if (body.role == 2u) {
            if (sawTerrain) return false;
            sawTerrain = true;
        }
        if (body.role == 1u || (body.ownerHi == 0u && body.ownerLo == actor)) continue;
        float distance;
        if (body.role == 0u) {
            const precise float3 low = body.center - body.half;
            const precise float3 high = body.center + body.half;
            if (!all(isfinite(low)) || !all(isfinite(high)) || any(low > high)) return false;
            if (LegionAirborneBoxRay(origin, range, low, high, distance) && distance < best) {
                hit = true;
                best = distance;
                const precise float hitY = origin.y - distance;
                groundY = hitY;
                normalY = 1.0f;
            }
        } else {
            const float spacing = asfloat(body.pad0);
            const float2 nativeOrigin = float2(asfloat(body.pad1), asfloat(body.pad2));
#ifdef LEGION_AIRBORNE_EXPORTED_FLAT_GROUND
            // ExportLegionResidentMotionBodies rejects every varying height
            // field. An admitted constant plane can have a non-zero elevation
            // without the extra metadata required by the zero-grid audit.
            if (body.half.y == 0.0f) {
                if (MotionFlatTerrainRay(body, origin, range, distance) && distance < best) {
                    hit = true;
                    best = distance;
                    groundY = body.center.y;
                    normalY = 1.0f;
                }
                continue;
            }
#endif
            // A zero sample count denotes an unsupported nonzero or cooked
            // heightfield, not absent terrain and never a clear ray.
            if (!isfinite(spacing) || !(spacing > 0.0001f) || !isfinite(spacing * 2.0f) || !all(isfinite(nativeOrigin)) ||
                asuint(body.center.y) != 0u || !(body.half.y >= 3.0f && body.half.y <= 4096.0f) ||
                floor(body.half.y) != body.half.y) return false;
            float terrainNormalY;
            if (LegionAirborneZeroTerrainRay(origin, range, nativeOrigin, spacing, (uint)body.half.y, distance, terrainNormalY) &&
                distance < best) {
                hit = true;
                best = distance;
                groundY = 0.0f;
                normalY = terrainNormalY;
            }
        }
    }
    return true;
}

bool LegionAirborneAdvance(float3 root, float3 velocity, float airTime, float remaining, float groundY,
    float dt, float drag, float probePhase, float groundOffset, float minNormalY, uint actor, uint bodyCount,
    bool groundingEnabled, out LegionAirborneAdvanceResult outStep) {
    outStep = (LegionAirborneAdvanceResult)0;
    if (!actor || !all(isfinite(root)) || !all(isfinite(velocity)) || !isfinite(airTime) || airTime < 0.0f ||
        !isfinite(remaining) || !(remaining > 0.0f) || !isfinite(groundY) || !isfinite(dt) || !(dt > 0.0f) ||
        !isfinite(drag) || drag < 0.0f || drag > 1.0f || !isfinite(probePhase) || probePhase < 0.0f ||
        probePhase > (1.0f / 15.0f) || !isfinite(groundOffset) || !isfinite(minNormalY) ||
        minNormalY < 0.0f || minNormalY > 1.0f) return false;

    const precise float remainingAfter = remaining - dt;
    const precise float airTimeAfter = airTime + dt;
    const precise float gravityStep = 18.0f * dt;
    const precise float halfGravityStep = 9.0f * dt;
    const precise float adjustedMidVY = velocity.y - halfGravityStep;
    const precise float3 delta = float3(velocity.x * dt, adjustedMidVY * dt, velocity.z * dt);
    const precise float3 predicted = root + delta;
    const precise float3 nextVelocity = float3(velocity.x * drag, velocity.y - gravityStep, velocity.z * drag);
    if (!all(isfinite(predicted)) || !all(isfinite(nextVelocity)) || !isfinite(airTimeAfter)) return false;

#ifdef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
    [branch] if (SiegeWorld(bodyCount)) {
        // The old deck may no longer exist. Test this tick's descent, not a
        // ray starting two metres above the new foot (which can reattach to a
        // roof). Timeout is never a contact, even after a second floor breaks.
        bool landed=false;
        float y=predicted.y;
        if (groundingEnabled && nextVelocity.y<=0.f && predicted.y<=root.y) {
            float floorY,ny,topY;
            const float3 from=float3(predicted.x,root.y+.004f,predicted.z);
            bool floorHit=SiegeFloor(from,root.y-predicted.y+.005f,actor,0u,floorY,ny)
                && ny>=minNormalY && floorY<=root.y+.001f && floorY>=predicted.y-.001f;
            bool topHit=SiegeBlockerTop(predicted.xz,root.y,predicted.y,actor,topY);
            landed=floorHit || topHit;
            if (landed) y=floorHit ? max(floorY,topY) : topY;
            outStep.flags=LegionAirborneProbed;
            if (landed) outStep.flags|=LegionAirborneAcceptedGround|LegionAirborneLandedContact;
        }
        outStep.root=float3(predicted.x,y,predicted.z);
        outStep.velocity=landed ? 0.f : nextVelocity;
        outStep.airTime=landed ? 0.f : airTimeAfter;
        outStep.remaining=landed ? 0.f : max(dt,remainingAfter);
        outStep.groundY=y;
        return true;
    }
#endif

    uint flags = 0u;
    const bool descending = nextVelocity.y <= 0.0f;
    precise float cachedY = groundY;
    if (groundingEnabled) {
        const precise float previousTime = airTime + probePhase;
        const precise float currentTime = airTimeAfter + probePhase;
        const precise float previousScaled = previousTime * 15.0f;
        const precise float currentScaled = currentTime * 15.0f;
        if (!(currentScaled < 4294967040.0f)) return false;
        const bool cadence = floor(previousScaled) != floor(currentScaled);
        const precise float nearHeight = cachedY + 2.25f;
        if (airTime <= 0.00001f || cadence || (descending && predicted.y <= nearHeight)) {
            const precise float3 origin = float3(predicted.x, predicted.y + 2.0f, predicted.z);
            bool hit;
            float rayY, normalY;
            if (!all(isfinite(origin)) || !LegionAirborneGroundProbe(origin, actor, bodyCount, hit, rayY, normalY)) return false;
            flags |= LegionAirborneProbed;
            if (hit && normalY >= minNormalY) {
                cachedY = rayY + groundOffset;
                if (!isfinite(cachedY)) return false;
                flags |= LegionAirborneAcceptedGround;
            }
        }
    }

    const precise float contactHeight = cachedY + 0.10f;
    const bool touchedGround = descending && predicted.y <= contactHeight;
    const bool timedOut = descending && remainingAfter <= 0.0f;
    if (touchedGround) flags |= LegionAirborneLandedContact;
    if (timedOut) flags |= LegionAirborneLandedTimeout;
    const bool landed = touchedGround || timedOut;
    outStep.root = landed ? float3(predicted.x, cachedY, predicted.z) : predicted;
    outStep.velocity = landed ? 0.0f : nextVelocity;
    outStep.airTime = landed ? 0.0f : airTimeAfter;
    outStep.remaining = !landed && remainingAfter > 0.0f ? remainingAfter : 0.0f;
    outStep.groundY = cachedY;
    outStep.flags = flags;
    return true;
}

#endif

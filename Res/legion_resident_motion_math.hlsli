#ifndef ISEKAI_LEGION_RESIDENT_MOTION_MATH_HLSLI
#define ISEKAI_LEGION_RESIDENT_MOTION_MATH_HLSLI

#include "legion_resident_velocity_math.hlsli"
#include "legion_resident_actor_state.hlsli"

struct MotionBody {
    float3 center; uint role;
    float3 half; uint ownerLo;
    uint ownerHi; uint pad0; uint pad1; uint pad2;
};

StructuredBuffer<MotionBody> motionBodies : register(t1);

static const float MotionMinTravel = 0.0001f;
static const float MotionWallGap = 0.035f;
static const float MotionFloatMax = 3.402823466e+38f;
static const uint MotionProbeSupport = 1u << 0;
static const uint MotionFirstHit = 1u << 2;
static const uint MotionPenetration = 1u << 3;
static const uint MotionSupportAccepted = 1u << 4;
static const uint MotionProbeBeforeMove = 1u << 5;
static const uint MotionPreSupportAccepted = 1u << 6;
static const uint MotionIntegrateGroundVelocity = 1u << 7;

struct MotionContact {
    bool hit;
    bool penetrating;
    float travel;
    float depth;
    float3 normal;
    uint ownerLo;
    uint ownerHi;
};

float MotionDot(float2 a, float2 b) {
    precise float d = a.x * b.x + a.y * b.y;
    return d;
}

float MotionLength(float2 v) {
    // Common motions are well-conditioned. Scale only outside the range in
    // which squaring can overflow or lose a representable tiny result.
    const float scale = max(abs(v.x), abs(v.y));
    if (scale == 0.0f) return 0.0f;
    if (scale < 1.0e-18f || scale > 1.0e18f) {
        precise float2 unit = v / scale;
        precise float scaledLength = scale * sqrt(MotionDot(unit, unit));
        return scaledLength;
    }
    return sqrt(MotionDot(v, v));
}

float MotionStepTowardZero(float v) {
    return v == 0.0f ? v : asfloat(asuint(v) - 1u);
}

float2 MotionBoundLength(float2 v, float maximum) {
    const float magnitude = MotionLength(v);
    if (magnitude <= maximum) return v;
    precise float2 bounded = v * (maximum / magnitude);
    for (uint i = 0; i < 3 && MotionLength(bounded) > maximum; ++i) {
        bounded = float2(MotionStepTowardZero(bounded.x), MotionStepTowardZero(bounded.y));
    }
    return MotionLength(bounded) <= maximum ? bounded : float2(0.0f, 0.0f);
}

struct MotionPlanes { float2 first; float2 second; float2 third; uint count; };

bool MotionFeasible(float2 candidate, MotionPlanes planes, float tolerance) {
    if (!all(isfinite(candidate))) return false;
    if (planes.count > 0u && MotionDot(candidate, planes.first) < -tolerance) return false;
    if (planes.count > 1u && MotionDot(candidate, planes.second) < -tolerance) return false;
    if (planes.count > 2u && MotionDot(candidate, planes.third) < -tolerance) return false;
    return true;
}

float2 MotionConstrain(float2 request, MotionPlanes planes) {
    const float tolerance = 2.0e-7f * MotionLength(request);
    if (MotionFeasible(request, planes, tolerance)) return request;
    float2 best = 0.0f;
    float bestError = MotionDot(request, request);
    for (uint i = 0; i < planes.count; ++i) {
        const float2 plane = i == 0u ? planes.first : i == 1u ? planes.second : planes.third;
        precise float2 candidate = request - plane * MotionDot(request, plane);
        if (!MotionFeasible(candidate, planes, tolerance)) continue;
        precise float2 difference = candidate - request;
        const float error = MotionDot(difference, difference);
        if (isfinite(error) && error < bestError) {
            best = candidate;
            bestError = error;
        }
    }
    return best;
}

float3 MotionNormalizeOr(float3 value, float3 fallback) {
    precise float len2 = value.x * value.x + value.y * value.y + value.z * value.z;
    if (len2 <= 1.0e-8f || (asuint(len2) & 0x7f800000u) == 0x7f800000u) return fallback;
    precise float inv = 1.0f / sqrt(len2);
    return value * inv;
}

bool MotionRaySlab(float origin, float direction, float minimum, float maximum, float3 axis,
    inout float distance, inout float farthest, inout float3 normal) {
    const bool parallel = abs(direction) < 1.0e-6f;
    if (parallel) return origin >= minimum && origin <= maximum;
    // FXC specializes the downward ray's constant zero axes even when this
    // branch was returned above. Keep that unreachable division finite too.
    const float divisor = parallel ? 1.0f : direction;
    precise float inv = 1.0f / divisor;
    precise float nearT = (minimum - origin) * inv;
    precise float farT = (maximum - origin) * inv;
    if (nearT > farT) {
        const float tmp = nearT;
        nearT = farT;
        farT = tmp;
    }
    if (nearT > distance) {
        distance = nearT;
        normal = inv >= 0.0f ? -axis : axis;
    }
    farthest = min(farthest, farT);
    return distance <= farthest;
}

bool MotionRayBox(float3 origin, float3 direction, float3 center, float3 halfExtent, float maxDistance,
    out float distance, out float3 normal) {
    precise float3 minimum = center - halfExtent;
    precise float3 maximum = center + halfExtent;
    distance = 0.0f;
    normal = 0.0f;
    float farthest = maxDistance;
    if (!MotionRaySlab(origin.x, direction.x, minimum.x, maximum.x, float3(1,0,0), distance, farthest, normal)) return false;
    if (!MotionRaySlab(origin.y, direction.y, minimum.y, maximum.y, float3(0,1,0), distance, farthest, normal)) return false;
    if (!MotionRaySlab(origin.z, direction.z, minimum.z, maximum.z, float3(0,0,1), distance, farthest, normal)) return false;
    if (distance < 0.0f || distance > maxDistance) return false;
    if (all(normal == 0.0f)) normal = MotionNormalizeOr(-direction, float3(0.0f, 1.0f, 0.0f));
    return true;
}

void MotionConsiderFace(float distance, float3 face, inout float best, inout float3 normal) {
    if (distance < best) { best = distance; normal = face; }
}

float3 MotionNearestBoxFace(float3 pointOnFace, float3 minimum, float3 maximum) {
    // CPU chooses the first of x-, x+, y-, y+, z-, z+ at equal distance.
    precise float3 toMinus = abs(pointOnFace - minimum);
    precise float3 toPlus = abs(maximum - pointOnFace);
    float best = toMinus.x;
    float3 normal = float3(-1.0f, 0.0f, 0.0f);
    MotionConsiderFace(toPlus.x, float3(1,0,0), best, normal);
    MotionConsiderFace(toMinus.y, float3(0,-1,0), best, normal);
    MotionConsiderFace(toPlus.y, float3(0,1,0), best, normal);
    MotionConsiderFace(toMinus.z, float3(0,0,-1), best, normal);
    MotionConsiderFace(toPlus.z, float3(0,0,1), best, normal);
    return normal;
}

#if defined(ISEKAI_LEGION_DEVICE_MOTION_COMMON) || defined(ISEKAI_LEGION_DEVICE_COMBAT_COMMON)
bool MotionFlatTerrainRay(MotionBody body, float3 origin, float range, out float distance);
#include "legion_device_siege_world.hlsli"
#endif

MotionContact MotionSweep(float3 origin, float3 queryHalf, float2 move, uint entity, uint bodyCount) {
    MotionContact best = (MotionContact)0;
    const float maxDistance = sqrt(MotionDot(move, move));
    const float3 direction = MotionNormalizeOr(float3(move.x, 0.0f, move.y), float3(0.0f, 0.0f, 1.0f));
    float bestDepth = MotionFloatMax;
    float bestTravel = MotionFloatMax;
#ifdef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
    const uint3 span=SiegeSweepSpan(origin.xz,move,queryHalf.xz,bodyCount);
    [loop] for (uint i=span.x; i<span.y; ++i) {
        uint index=i;
        [branch] if (span.z) index=SiegeBodyIndex(i);
        const MotionBody body=motionBodies[index];
#else
    for (uint i = 0; i < bodyCount; ++i) {
        const MotionBody body = motionBodies[i];
#endif
        if (body.role != 1u || (body.ownerHi == 0u && body.ownerLo == entity)) continue;
        precise float3 centerDelta = origin - body.center;
        precise float3 combined = queryHalf + body.half;
        precise float3 overlap = combined - abs(centerDelta);
        if (all(overlap > 0.0f)) {
            float depth = overlap.x;
            float3 shallowNormal = float3(centerDelta.x >= 0.0f ? 1.0f : -1.0f, 0, 0);
            if (overlap.y < depth) {
                depth = overlap.y;
                shallowNormal = float3(0, centerDelta.y >= 0.0f ? 1.0f : -1.0f, 0);
            }
            if (overlap.z < depth) {
                depth = overlap.z;
                shallowNormal = float3(0, 0, centerDelta.z >= 0.0f ? 1.0f : -1.0f);
            }
            if (depth < bestDepth) {
                bestDepth = depth;
                best.hit = true;
                best.penetrating = true;
                best.travel = 0.0f;
                best.depth = depth;
                best.normal = shallowNormal;
                best.ownerLo = body.ownerLo;
                best.ownerHi = body.ownerHi;
            }
        }
        if (best.penetrating || !(maxDistance > 1.0e-6f)) continue;
        float distance;
        float3 normal;
        if (!MotionRayBox(origin, direction, body.center, combined, maxDistance, distance, normal)) continue;
        if (distance <= 1.0e-5f) {
            precise float3 minimum = body.center - combined;
            precise float3 maximum = body.center + combined;
            // At an edge/corner, leaving even one contacted slab rejects
            // only that body, not another obstruction further down the ray.
            if (((origin.x <= minimum.x) && (direction.x <= 0.0f)) ||
                ((origin.x >= maximum.x) && (direction.x >= 0.0f)) ||
                ((origin.y <= minimum.y) && (direction.y <= 0.0f)) ||
                ((origin.y >= maximum.y) && (direction.y >= 0.0f)) ||
                ((origin.z <= minimum.z) && (direction.z <= 0.0f)) ||
                ((origin.z >= maximum.z) && (direction.z >= 0.0f))) continue;
            normal = MotionNearestBoxFace(origin, minimum, maximum);
        }
        // Strict comparisons keep the original dense body's answer on ties.
        if (distance < bestTravel) {
            bestTravel = distance;
            best.hit = true;
            best.travel = distance;
            best.normal = normal;
            best.ownerLo = body.ownerLo;
            best.ownerHi = body.ownerHi;
        }
    }
    return best;
}

bool MotionFlatTerrainRay(MotionBody body, float3 origin, float range, out float distance) {
    distance = 0.0f;
    // Constant heights only. The CPU exporter puts these records after
    // solid bodies and supplies the real footprint and source grid spacing.
    if (any(abs(origin.xz - body.center.xz) > body.half.xz)) return false;
    const float spacing = asfloat(body.pad0);
    if (!isfinite(spacing) || spacing <= 0.0f) return false;
    const uint steps = min(256u, max(16u, (uint)(range / max(spacing, 0.25f)) + 1u));
    float previousT = 0.0f;
    float previousDiff = 0.0f;
    for (uint i = 0; i <= steps; ++i) {
        precise float t = range * (float)i / (float)steps;
        precise float diff = (origin.y + (-1.0f) * t) - body.center.y;
        if (abs(diff) <= 0.002f || (i > 0u && previousDiff > 0.0f && diff <= 0.0f)) {
            float lo = i > 0u ? previousT : t;
            float hi = t;
            [unroll]
            for (uint refine = 0; refine < 8; ++refine) {
                precise float mid = (lo + hi) * 0.5f;
                if (origin.y + (-1.0f) * mid > body.center.y) lo = mid;
                else hi = mid;
            }
            distance = (lo + hi) * 0.5f;
            return true;
        }
        previousT = t;
        previousDiff = diff;
    }
    return false;
}

void MotionGroundSnap(MotionRequest request, uint bodyCount, inout MotionResult result) {
#ifdef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
    [branch] if (SiegeWorld(bodyCount)) {
        // Match the native localStationSupportOnly motor. Never clamp an
        // unreachable floor into a reachable step or invent a ground offset.
        float y,ny;
        if (!SiegeFloor(result.root+float3(0,.38f,0),.38f+.42f,request.entity,0u,y,ny)) return;
        float change=y-result.root.y;
        if (ny<request.minNormalY || change>.38f || change<-.42f || !isfinite(change)) return;
        result.flags|=MotionSupportAccepted;
        if (abs(change)>.001f) result.root.y=y;
        return;
    }
#endif
    precise float3 origin = float3(result.root.x, result.root.y + request.probeUp, result.root.z);
    precise float maxDistance = request.probeUp + request.probeDown;
    if (!(maxDistance > 0.0f)) return;
    float distance = MotionFloatMax;
    float normalY = 0.0f;
    float groundY = 0.0f;
    for (uint i = 0; i < bodyCount; ++i) {
        const MotionBody body = motionBodies[i];
        if (body.ownerHi == 0u && body.ownerLo == request.entity) continue;
        float hitDistance;
        if (body.role == 0u) {
            float3 hitNormal;
            if (MotionRayBox(origin, float3(0.0f, -1.0f, 0.0f), body.center, body.half, maxDistance,
                hitDistance, hitNormal) && hitDistance < distance) {
                distance = hitDistance;
                normalY = hitNormal.y;
                groundY = origin.y + (-1.0f) * distance;
            }
        } else if (body.role == 2u && MotionFlatTerrainRay(body, origin, maxDistance, hitDistance) && hitDistance < distance) {
            distance = hitDistance;
            normalY = 1.0f;
            groundY = body.center.y;
        }
    }
    if (!(distance < MotionFloatMax) || normalY < request.minNormalY) return;
    precise float targetY = groundY + request.offsetY;
    precise float deltaY = targetY - result.root.y;
    if (!isfinite(deltaY)) return;
    result.flags |= MotionSupportAccepted;
    if (abs(deltaY) <= 0.001f) return;
    precise float snappedY = targetY;
    if (deltaY > request.snapUp) snappedY = result.root.y + request.snapUp;
    else if (deltaY < -request.snapDown) snappedY = result.root.y - request.snapDown;
    if (abs(snappedY - result.root.y) > 0.001f) result.root.y = snappedY;
}

// The caller has already computed steering/velocity/step travel limits and
// narrowed the snapshot to supported planar fallback shapes/roles. This stage
// never reads the CPU reference output or invents support on an absent ray.
struct MotionSolveResult {
    MotionResult motion;
    float2 velocity;
};
MotionSolveResult MotionSolved(MotionResult motion, float2 velocity) {
    MotionSolveResult solved = (MotionSolveResult)0;
    solved.motion = motion;
    solved.velocity = velocity;
    return solved;
}
MotionSolveResult SolveLegionGroundMotion(MotionRequest req, uint bodyCount,
    LegionGroundVelocityStep velocityStep, float2 initialVelocity) {
    float2 velocity = initialVelocity;
    MotionResult result = (MotionResult)0;
    result.root = req.root;
    result.entity = req.entity;
    result.generation = req.generation;
    if ((req.flags & MotionProbeBeforeMove) != 0u) {
        MotionGroundSnap(req, bodyCount, result);
        if ((result.flags & MotionSupportAccepted) != 0u) result.flags = MotionPreSupportAccepted;
        req.root = result.root;
        req.center.y = result.root.y + req.centerOffsetY;
    }
    const bool integrate = (req.flags & MotionIntegrateGroundVelocity) != 0u;
    if (integrate) {
        velocity = velocityStep.velocity;
        req.move = velocityStep.displacement;
    }
    if (integrate && velocityStep.displacementLength <= MotionMinTravel) {
        velocity = FinishLegionGroundVelocity(velocity, velocityStep.limitedTravel,
            req.travelLimit, velocityStep.displacementLength);
        return MotionSolved(result, velocity);
    }
    if (!all(isfinite(req.move))) return MotionSolved(result, velocity);
    const float initialLength = MotionLength(req.move);
    if (!isfinite(initialLength) || initialLength <= MotionMinTravel) return MotionSolved(result, velocity);

    precise float2 delta = 0.0f;
    precise float path = 0.0f;
    float2 remaining = req.move;
    MotionPlanes planes = (MotionPlanes)0;
    for (uint iteration = 0; iteration < 3; ++iteration) {
        float magnitude = MotionLength(remaining);
        const float budget = max(0.0f, initialLength - path);
        if (!all(isfinite(remaining)) || !isfinite(magnitude) || magnitude <= MotionMinTravel || budget <= MotionMinTravel) break;
        if (magnitude > budget) {
            remaining = MotionBoundLength(remaining, budget);
            magnitude = MotionLength(remaining);
        }
        if (magnitude <= MotionMinTravel) break;

        precise float3 origin = req.center + float3(delta.x, 0.0f, delta.y);
        const MotionContact hit = MotionSweep(origin, req.half, remaining, req.entity, bodyCount);
        if (integrate) velocity = ApplyLegionGroundVelocityContact(velocity, hit.hit ? 1u : 0u,
            hit.penetrating ? 1u : 0u, hit.travel, hit.normal, hit.depth);
        if (hit.hit && (result.flags & MotionFirstHit) == 0u) {
            result.flags |= MotionFirstHit;
            result.ownerLo = hit.ownerLo;
            result.ownerHi = hit.ownerHi;
        }
        if (!isfinite(hit.travel) || hit.travel < 0.0f || !all(isfinite(hit.normal)) ||
            !isfinite(hit.depth) || hit.depth < 0.0f || (hit.penetrating && !hit.hit)) break;
        if (hit.penetrating) {
            result.flags |= MotionPenetration;
            break;
        }
        float2 normal = 0.0f;
        if (hit.hit) {
            const float normalLength = MotionLength(hit.normal.xz);
            if (abs(hit.normal.y) > 0.0001f || !isfinite(normalLength) || normalLength <= 1.0e-6f) break;
            normal = hit.normal.xz * (1.0f / normalLength);
        }
        const float acceptedLength = hit.hit ? max(0.0f, min(magnitude, hit.travel - MotionWallGap)) : magnitude;
        float2 accepted = 0.0f;
        if (acceptedLength > MotionMinTravel) {
            // A validated clear first sweep spends exactly the original
            // request: native length/length is 1 and the request is already
            // within its budget. Don't approximate that identity on the GPU.
            const bool fullFirstSegment = iteration == 0u && !hit.hit && magnitude <= budget;
            const float2 stepDelta = fullFirstSegment ? remaining :
                MotionBoundLength(remaining * (acceptedLength / magnitude), min(acceptedLength, budget));
            precise float2 endpoint = delta + stepDelta;
            const float actualLength = fullFirstSegment ? magnitude : MotionLength(stepDelta);
            if (!all(isfinite(stepDelta)) || !all(isfinite(endpoint)) || !isfinite(actualLength)) break;
            if (actualLength > MotionMinTravel) {
                accepted = stepDelta;
                delta = endpoint;
                path += actualLength;
            }
        }
        if (!hit.hit) break;
        if (planes.count == 0u) planes.first = normal;
        else if (planes.count == 1u) planes.second = normal;
        else planes.third = normal;
        ++planes.count;
        precise float2 unconsumed = remaining - accepted;
        const float2 constrained = MotionConstrain(unconsumed, planes);
        if (!all(isfinite(constrained))) break;
        if (MotionLength(accepted) <= MotionMinTravel && MotionLength(constrained - remaining) <= MotionMinTravel) break;
        remaining = constrained;
    }

    if (MotionLength(delta) > MotionMinTravel) {
        precise float3 position = req.root + float3(delta.x, 0.0f, delta.y);
        result.root = position;
        if ((req.flags & MotionProbeSupport) != 0u) MotionGroundSnap(req, bodyCount, result);
#ifdef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
        if (SiegeWorld(bodyCount) && !(result.flags & MotionSupportAccepted)) {
            result.root=req.root;
            return MotionSolved(result,0.f);
        }
#endif
    }
    if (integrate) velocity = FinishLegionGroundVelocity(velocity, velocityStep.limitedTravel, req.travelLimit, path);
    return MotionSolved(result, velocity);
}

#endif

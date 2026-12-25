#ifndef ISEKAI_LEGION_RESIDENT_BODY_MATH_HLSLI
#define ISEKAI_LEGION_RESIDENT_BODY_MATH_HLSLI

#include "legion_resident_motion_math.hlsli"

// One CPU-ordered pair of bottom-origin hard upright capsules. This is not
// a broadphase or permission to run pairs that share an actor concurrently.
// Compile IEEE-strict. The CPU mixes float setup with double quadratic
// arithmetic; build the optional wide variant on FP64-capable hardware and
// corroborate decisions at tangency, penetration and correction thresholds.
// The default FP32 variant is a diagnostic candidate, not exact authority.
#ifndef LEGION_BODY_CONTACT_FP64
#define LEGION_BODY_CONTACT_FP64 0
#endif
#ifndef LEGION_BODY_SHARE_RNE_PROBE
#define LEGION_BODY_SHARE_RNE_PROBE 0
#endif
#ifndef LEGION_BODY_SHARE_U32_RNE_PROBE
#define LEGION_BODY_SHARE_U32_RNE_PROBE 0
#endif
#ifndef LEGION_BODY_ENDPOINT_LENGTH_RNE
#define LEGION_BODY_ENDPOINT_LENGTH_RNE 0
#endif
#ifndef LEGION_BODY_SWEPT_NORMAL_RNE
#define LEGION_BODY_SWEPT_NORMAL_RNE 0
#endif
#if LEGION_BODY_ENDPOINT_LENGTH_RNE && !LEGION_BODY_CONTACT_FP64
#error Endpoint length refinement requires FP64 midpoint comparisons
#endif
#if LEGION_BODY_SWEPT_NORMAL_RNE && !LEGION_BODY_ENDPOINT_LENGTH_RNE
#error Swept normal refinement uses the verified wide squared-midpoint path
#endif
#if LEGION_BODY_SHARE_RNE_PROBE && LEGION_BODY_SHARE_U32_RNE_PROBE
#error Select only one isolated hard-body share probe
#endif

#if LEGION_BODY_ENDPOINT_LENGTH_RNE
float LegionBodyRefineEndpointLength(float x, float z, float seed) {
    // Keep zero, exceptional, and scaled emergency paths untouched. Normal
    // body overlap coordinates never need these ranges. Refine the length
    // using squared binary32 midpoints, without asking DX for another sqrt.
    const uint initial = asuint(seed);
    if (initial < 0x21000000u || initial > 0x5e000000u) return seed;
    const precise double wx = double(x), wz = double(z);
    const precise double square = wx * wx + wz * wz;
    uint bits = initial;
    [loop] for (uint i = 0u; i < 4u; ++i) {
        const precise double value = double(asfloat(bits));
        const precise double lo = (double(asfloat(bits - 1u)) + value) * 0.5;
        const precise double hi = (value + double(asfloat(bits + 1u))) * 0.5;
        const precise double loSq = lo * lo, hiSq = hi * hi;
        const bool odd = (bits & 1u) != 0u;
        if (square < loSq || (square == loSq && odd)) --bits;
        else if (square > hiSq || (square == hiSq && odd)) ++bits;
        else return asfloat(bits);
    }
    // This branch is diagnostic: mark an unbracketed seed unsupported in
    // the solver rather than silently publishing a guessed result.
    return asfloat(0x7fc00000u);
}
#endif

#if LEGION_BODY_SWEPT_NORMAL_RNE
float LegionBodySweptNormalComponent(float component, float length) {
    const uint sign = asuint(component) & 0x80000000u;
    const float magnitude = LegionMotorDivide(abs(component), length);
    return asfloat(asuint(magnitude) | sign);
}
#endif

#if (LEGION_BODY_SHARE_RNE_PROBE || LEGION_BODY_SHARE_U32_RNE_PROBE) && !LEGION_BODY_CONTACT_FP64
#error Share probes require the unchanged FP64 hard-body CCD for the comparison
#endif
#if LEGION_BODY_SHARE_RNE_PROBE
#include "legion_resident_body_share_rne.hlsli"
#elif LEGION_BODY_SHARE_U32_RNE_PROBE
#include "legion_resident_body_share_u32_rne.hlsli"
#endif
#if LEGION_BODY_CONTACT_FP64
typedef double LegionBodyWide;

double LegionBodyWideSqrt(double value) {
    if (!(value > 0.0)) return 0.0;
    // A live DX12/SM5 trace measured positive swept discriminants yielding
    // zero from the old exponent-reconstruction/division chain. SM5 sqrt
    // itself is FP32: seed there in a normal range, then refine the residual
    // with the original wide operand. Avoid dynamic double bit decomposition
    // and ddiv here; the original stable quadratic still uses its wide divide.
    if (value > asdouble(0xffffffffu, 0x7fefffffu)) return value;
    const double minSeed = asdouble(0u, (1023u - 100u) << 20u);
    const double maxSeed = asdouble(0u, (1023u + 100u) << 20u);
    precise double v = value;
    precise double scale = 1.0;
    // Only extreme inputs need rescaling. Exact powers of two avoid losing
    // the original significand. The shift is smaller than the seed interval,
    // so no input can ping-pong across it; six cover finite binary64.
    [loop] for (uint i = 0u; i < 6u; ++i) {
        if (v < minSeed) {
            v *= asdouble(0u, (1023u + 192u) << 20u);
            scale *= asdouble(0u, (1023u - 96u) << 20u);
        } else if (v > maxSeed) {
            v *= asdouble(0u, (1023u - 192u) << 20u);
            scale *= asdouble(0u, (1023u + 96u) << 20u);
        } else break;
    }
    const float seed = float(v);
    precise double r = double(sqrt(seed));
    precise double halfInv = 0.5 * double(rsqrt(seed));
    r += (v - r * r) * halfInv;
    r += (v - r * r) * halfInv;
    return r * scale;
}

float LegionBodyHypot(float x, float z) {
    // Keep the already validated scale-safe XZ length in the contact normal
    // path. The same-cohort driver probe showed the exponent-reconstructed
    // wide sqrt reach the coincident branch for ordinary, nonzero XZ gaps.
    // Wide arithmetic is still used for the swept quadratic below.
    return MotionLength(float2(x, z));
}
#else
typedef float LegionBodyWide;
float LegionBodyWideSqrt(float value) { return sqrt(value); }
float LegionBodyHypot(float x, float z) { return MotionLength(float2(x, z)); }
#endif

struct LegionHardBody {
    float3 start; float radius;
    float3 end; float height;
    uint id;
#ifdef LEGION_BODY_OPEN_REGION
    float openReach; // certified XZ clearance about start, zero near a wall
#ifdef ISEKAI_LEGION_DEVICE_MOTION_COMMON
    uint actorRow; // private solver value, never part of a bound buffer
#endif
#endif
};

// Identical semantic fields to CharacterBodyContact::Contact.
struct LegionHardContact { float nx, nz, correction, diagnosticSweptRoot; };

LegionHardContact LegionBodyContact(float nx, float nz, float correction) {
    LegionHardContact result;
    result.nx = nx;
    result.nz = nz;
    result.correction = correction;
    result.diagnosticSweptRoot = -1.0f; // no accepted swept-quadratic branch
    return result;
}

bool LegionBodyValid(LegionHardBody b) {
    return b.id != 0u && all(isfinite(b.start)) && all(isfinite(b.end)) &&
        isfinite(b.radius) && isfinite(b.height) && b.radius > 0.0f && b.height >= 2.0f * b.radius;
}

bool LegionBodySweptZMayTouch(LegionHardBody a, LegionHardBody b) {
    precise float start = a.start.z - b.start.z;
    precise float end = a.end.z - b.end.z;
    precise float radius = a.radius + b.radius;
    if (!isfinite(start) || !isfinite(end) || !isfinite(radius) || radius <= 0.0f) return true;
    precise float pad = (abs(start) + abs(end) + radius + 1.0f) * 8.0f * 1.1920928955078125e-7f;
    precise float limit = radius + pad;
    return !((start > limit && end > limit) || (start < -limit && end < -limit));
}

float LegionBodySideRadius(LegionHardBody a, LegionHardBody b, float ay, float by) {
    precise float aGap = (ay + a.radius) - (by + b.height - b.radius);
    precise float bGap = (by + b.radius) - (ay + a.height - a.radius);
    const float vertical = max(0.0f, max(aGap, bGap));
    precise float sum = a.radius + b.radius;
    precise float square = (sum - vertical) * (sum + vertical);
    return sqrt(max(0.0f, square));
}

float LegionBodyDepth(LegionHardBody a, LegionHardBody b) {
    return max(0.0f, LegionBodySideRadius(a, b, a.end.y, b.end.y) -
        LegionBodyHypot(a.end.x - b.end.x, a.end.z - b.end.z));
}

float LegionBodyProjectedCorrection(float radius, float x, float z, float nx, float nz) {
    precise float overlap = radius - x * nx - z * nz;
    return max(0.0f, overlap);
}

LegionHardContact LegionBodyDetect(LegionHardBody a, LegionHardBody b) {
    const float endR = LegionBodySideRadius(a, b, a.end.y, b.end.y);
    if (!(endR > 0.0f)) return (LegionHardContact)0;

    precise float sx = a.start.x - b.start.x, sz = a.start.z - b.start.z;
    precise float x = a.end.x - b.end.x, z = a.end.z - b.end.z;
    precise float ex = x - sx, ez = z - sz;
    const float len = LegionBodyHypot(x, z), startLen = LegionBodyHypot(sx, sz);
    precise float dy = a.start.y - b.start.y, vy = (a.end.y - b.end.y) - dy;
    precise float lower = a.height - a.radius - b.radius, upper = b.height - b.radius - a.radius;
    const float gap0 = max(0.0f, max(dy - upper, -dy - lower));
    precise float sum = a.radius + b.radius;
    precise float sideSpeedSq = ex * ex + ez * ez;
    precise float startDistanceSq = startLen * startLen + gap0 * gap0;
    precise float outerThreshold = sum * sum - 1e-6f;
    if (sideSpeedSq > 1e-10f && startDistanceSq >= outerThreshold) {
        // At most two interior vertical-overlap cuts. An equal cut is
        // retained, matching the native sort and zero-width interval.
        float cuts[4];
        uint count = 2u;
        cuts[0] = 0.0f;
        cuts[1] = 1.0f;
        cuts[2] = 1.0f;
        cuts[3] = 1.0f;
        if (abs(vy) > 1e-7f) {
            precise float low = (-lower - dy) / vy, high = (upper - dy) / vy;
            const bool hasLow = low > 0.0f && low < 1.0f;
            const bool hasHigh = high > 0.0f && high < 1.0f;
            if (hasLow && hasHigh) {
                cuts[1] = min(low, high);
                cuts[2] = max(low, high);
                count = 4u;
            } else if (hasLow || hasHigh) {
                cuts[1] = hasLow ? low : high;
                count = 3u;
            }
        }
        for (uint i = 0u; i + 1u < count; ++i) {
            const float t0 = cuts[i], t1 = cuts[i + 1u];
            precise float midY = dy + (t0 + t1) * 0.5f * vy;
            const float g = midY > upper ? dy - upper : midY < -lower ? dy + lower : 0.0f;
            const float dg = (midY > upper || midY < -lower) ? vy : 0.0f;
            // These offsets round to float first even in the wide variant,
            // exactly where the native code assigns its promoted expressions.
            precise float oxF = sx + t0 * ex, ozF = sz + t0 * ez, ogF = g + t0 * dg;
            const LegionBodyWide ox = LegionBodyWide(oxF), oz = LegionBodyWide(ozF), og = LegionBodyWide(ogF);
            precise LegionBodyWide aa = LegionBodyWide(ex) * ex + LegionBodyWide(ez) * ez + LegionBodyWide(dg) * dg;
            precise LegionBodyWide inward = -(ox * ex + oz * ez + og * dg);
            if (inward <= LegionBodyWide(0.0)) continue;
            precise LegionBodyWide cc = ox * ox + oz * oz + og * og - LegionBodyWide(sum) * sum;
            precise LegionBodyWide disc = inward * inward - aa * cc;
            if (disc <= LegionBodyWide(0.0)) continue; // tangent, no correction
            precise LegionBodyWide sweptRoot = LegionBodyWideSqrt(disc);
            precise LegionBodyWide dt = max(LegionBodyWide(0.0), cc / (inward + sweptRoot));
            if (dt > LegionBodyWide(t1 - t0)) continue;
            precise float t = t0 + float(dt), ix = sx + t * ex, iz = sz + t * ez;
#if LEGION_BODY_SWEPT_NORMAL_RNE
            const float normalLength = LegionBodyRefineEndpointLength(ix, iz, LegionBodyHypot(ix, iz));
            if (!isfinite(normalLength)) return LegionBodyContact(0.0f, 0.0f, normalLength);
#else
            const float normalLength = LegionBodyHypot(ix, iz);
#endif
            if (normalLength <= 1e-5f) break;
#if LEGION_BODY_SWEPT_NORMAL_RNE
            const float nx = LegionBodySweptNormalComponent(ix, normalLength);
            const float nz = LegionBodySweptNormalComponent(iz, normalLength);
#else
            const float nx = ix / normalLength, nz = iz / normalLength;
#endif
            LegionHardContact swept = LegionBodyContact(nx, nz, LegionBodyProjectedCorrection(endR, x, z, nx, nz));
            swept.diagnosticSweptRoot = float(sweptRoot);
            return swept;
        }
    } else {
        precise float beforeAfterDot = sx * x + sz * z;
        if (startLen > 1e-5f && beforeAfterDot < 0.0f) {
            const float nx = sx / startLen, nz = sz / startLen;
            return LegionBodyContact(nx, nz, LegionBodyProjectedCorrection(endR, x, z, nx, nz));
        }
    }
#if LEGION_BODY_ENDPOINT_LENGTH_RNE
    const float endpointLen = LegionBodyRefineEndpointLength(x, z, len);
    if (!isfinite(endpointLen)) return LegionBodyContact(0.0f, 0.0f, endpointLen);
#else
    const float endpointLen = len;
#endif
    if (endpointLen >= endR) return (LegionHardContact)0;
    if (endpointLen > 1e-5f) return LegionBodyContact(x / endpointLen, z / endpointLen, endR - endpointLen);
    if (startLen > 1e-5f) return LegionBodyContact(sx / startLen, sz / startLen, endR);
    return LegionBodyContact(a.id < b.id ? 1.0f : -1.0f, 0.0f, endR);
}

struct LegionHardPair {
    float3 aEnd; float spentA;
    float3 bEnd; float spentB;
    LegionHardContact contact; uint supported;
    float spentAFirst, spentAThird;
};

// Mirrors only the ordinary CPU move callback: the extra clearance/deck
// support probes on localStationSupportOnly must not enter this helper.
// geometryReady requires the authoritative same-step world snapshot.
float LegionBodyTryMove(inout LegionHardBody actor, float2 normal, float distance, uint bodyCount) {
#ifdef LEGION_BODY_PINNED_ACTOR_ID
    // Device-owned formations may collide with a controller-owned actor.
    // Its share stays unspent so the A/B/A solver offers it to the other body.
    if (actor.id == LEGION_BODY_PINNED_ACTOR_ID) return 0.0f;
#endif
    if (distance <= 1e-5f) return 0.0f;
    precise float halfHeight = actor.height * 0.5f;
    precise float3 center = float3(actor.end.x, actor.end.y + halfHeight, actor.end.z);
    precise float2 requested = normal * distance;
#ifdef LEGION_BODY_OPEN_REGION
    // Entire swept path must still fit after ALL earlier pair corrections.
    // Twice the L1 length bounds the normalized segment and the tiny-motion
    // fallback axis; a large shove never inherits the original empty proof.
    const float2 used = abs(actor.end.xz - actor.start.xz);
    const float reach = max(used.x, used.y) + 2.0f * (abs(requested.x) + abs(requested.y));
    [branch] if (reach < actor.openReach) {
        actor.end.xz = actor.end.xz + requested;
        return distance;
    }
#endif
    float3 halfBody=float3(actor.radius,halfHeight,actor.radius);
    float clearance=.001f;
#if defined(ISEKAI_LEGION_DEVICE_MOTION_COMMON) && defined(LEGION_BODY_OPEN_REGION)
    [branch] if (SiegeWorld(bodyCount)) {
        // GroundMotion::CrowdWorldClearance encloses both the body capsule
        // and the walking spine. A crowd correction must not invalidate the
        // very next walking step by pushing a shoulder into a wall.
        float walk=units[actor.actorRow].halfExtent.x;
        float halfWalk=units[actor.actorRow].halfExtent.y;
        float y=units[actor.actorRow].centerOffset;
        float radius=max(actor.radius,walk+length(units[actor.actorRow].hurtOffset.xz));
        float low=min(actor.radius,y-halfWalk+walk);
        float high=max(actor.height-actor.radius,y+halfWalk-walk);
        center.y=actor.end.y+(low+high)*.5f;
        halfBody=float3(radius,(high-low)*.5f+radius,radius);
        clearance+=MotionWallGap;
        requested=normal*(distance+clearance);
    }
#endif
    const MotionContact hit=MotionSweep(center,halfBody,requested,actor.id,bodyCount);
    float allowed=hit.penetrating?0.f:!hit.hit?distance:clamp(hit.travel-clearance,0.f,distance);
#if defined(ISEKAI_LEGION_DEVICE_MOTION_COMMON) && defined(LEGION_BODY_OPEN_REGION)
    [branch] if (SiegeWorld(bodyCount) && allowed>.00001f)
        allowed=SiegeSupportedShare(actor.end,normal,allowed,actor.id);
#endif
    precise float2 endpoint = actor.end.xz + normal * allowed;
    actor.end.xz = endpoint;
    return allowed;
}

LegionHardPair LegionBodyResolveOrdinaryPair(LegionHardBody a, LegionHardBody b,
    uint bodyCount, bool geometryReady, bool protectedSupport) {
    LegionHardPair result = (LegionHardPair)0;
    result.aEnd = a.end;
    result.bEnd = b.end;
    if (!geometryReady || protectedSupport || a.id == b.id || !LegionBodyValid(a) || !LegionBodyValid(b)) return result;
    result.supported = 1u;
    if (!LegionBodySweptZMayTouch(a, b)) return result;
    const LegionHardContact contact = LegionBodyDetect(a, b);
    if (!isfinite(contact.correction) || !isfinite(contact.nx) || !isfinite(contact.nz)) {
        result.supported = 0u;
        return result;
    }
    result.contact = contact;
    if (!(contact.correction > 0.0001f)) return result;
    precise float wa = b.radius * b.radius, wb = a.radius * a.radius;
#if LEGION_BODY_SHARE_RNE_PROBE || LEGION_BODY_SHARE_U32_RNE_PROBE
    precise float numerator = contact.correction * wa;
    precise float denominator = wa + wb;
#if LEGION_BODY_SHARE_U32_RNE_PROBE
    uint shareBits;
    if (!LegionBodyTryRoundShareU32Rne(asuint(numerator), asuint(denominator), shareBits)) {
        result.supported = 0u;
        return result;
    }
    precise float share = asfloat(shareBits);
#else
    precise float share;
    if (!LegionBodyTryRoundShareRne(numerator, denominator, share)) {
        result.supported = 0u;
        return result;
    }
#endif
#else
    precise float share = contact.correction * wa / (wa + wb);
#endif
    const float2 normal = float2(contact.nx, contact.nz);
    const float first = LegionBodyTryMove(a, normal, share, bodyCount);
    const float second = LegionBodyTryMove(b, -normal, max(0.0f, contact.correction - first), bodyCount);
    precise float remaining = contact.correction - first - second;
    float extra = 0.0f;
    if (remaining > 0.0001f && first >= share - 0.0001f)
        extra = LegionBodyTryMove(a, normal, remaining, bodyCount);
    if (!all(isfinite(a.end)) || !all(isfinite(b.end))) {
        result.supported = 0u;
        return result;
    }
    result.aEnd = a.end;
    result.bEnd = b.end;
    result.spentA = first + extra;
    result.spentB = second;
    result.spentAFirst = first;
    result.spentAThird = extra;
    return result;
}

#endif

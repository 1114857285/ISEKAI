#ifndef ISEKAI_LEGION_RESIDENT_VELOCITY_MATH_HLSLI
#define ISEKAI_LEGION_RESIDENT_VELOCITY_MATH_HLSLI

#include "legion_resident_body_share_u32_rne.hlsli"

// The grounded XZ branch of EcsWorld::UpdateSimpleEnemyCombat's motor.
// Steering, support and the ordered sequence of actual contacts are separate.
struct LegionGroundVelocityRequest {
    float2 velocity;
    float2 direction;
    float desiredSpeed;
    float acceleration;
    float braking;
    float accelerationScale;
    float brakingScale;
    float dt;
    float maxTravelDistance;
};

struct LegionGroundVelocityStep {
    float2 desiredVelocity;
    float2 velocity;
    float2 displacement;
    float displacementLength;
    uint limitedTravel;
};

bool LegionVelocityFinite(float value) {
    return (asuint(value) & 0x7f800000u) != 0x7f800000u;
}

float LegionVelocityLengthSq(float2 value) {
    // LengthSq3({x, 0, z}), with the two squares kept separate from the sum.
    precise float lengthSq = value.x * value.x + value.y * value.y;
    return lengthSq;
}

float LegionVelocityFloor(float floorValue, float value) {
    // std::max(floorValue, value) prefers the first operand on NaN and ties.
    return floorValue < value ? value : floorValue;
}

float LegionVelocityNonnegativeSpeed(float requestedSpeed) {
    return LegionVelocityFinite(requestedSpeed) ? LegionVelocityFloor(0.0f, requestedSpeed) : 0.0f;
}

bool LegionRoundedSpeedAtLeast(float square, float threshold) {
    const uint t = asuint(threshold);
    const uint s = asuint(square);
    if (t == 0u) return true;
    if (s == 0u) return false;
    if (s >= 0x7f800000u) return s == 0x7f800000u;
    const uint te = t >> 23u;
    if (te == 0u) return true; // sqrt(minimum positive float) exceeds all subnormal thresholds.

    // Compare the already-rounded float square with the squared lower
    // midpoint of the threshold's rounding interval. At an exact power of
    // two (except the smallest normal), the previous float is half a ULP away.
    const uint significand = (t & 0x7fffffu) | 0x800000u;
    const bool halfPreviousGap = significand == 0x800000u && te > 1u;
    const uint n = halfPreviousGap ? 4u * significand - 1u : 2u * significand - 1u;
    const int unitExponent = int(te) - (halfPreviousGap ? 152 : 151);
    // Exact 25x25-bit square using two uint limbs, with explicit carry.
    const uint a = n & 0xffffu, b = n >> 16u;
    const uint lowProduct = a * a, crossTerm = 2u * a * b;
    const uint lo = lowProduct + (crossTerm << 16u);
    const uint hi = b * b + (crossTerm >> 16u) + (lo < lowProduct ? 1u : 0u);
    const int top = 32 + firstbithigh(hi);
    const int boundaryExponent = 2 * unitExponent + top;

    const uint se = s >> 23u;
    const int sourceTop = se != 0u ? 23 : firstbithigh(s);
    const int sourceExponent = se != 0u ? int(se) - 127 : sourceTop - 149;
    if (sourceExponent != boundaryExponent) return sourceExponent > boundaryExponent;
    const uint source = se != 0u ? (s & 0x7fffffu) | 0x800000u : s << uint(23 - sourceTop);
    const uint shift = uint(top - 23);
    // The midpoint significand is odd: its square has a nonzero discarded
    // bit. No binary32 square can be exactly on the midpoint (no tie here).
    return source > ((lo >> shift) | (hi << (32u - shift)));
}

float LegionRoundedMotorSqrt(float square) {
    const uint source = asuint(square);
    if (source == 0u || source >= 0x7f800000u) return square;
    // The device sqrt seeds the search; the integer midpoint predicate
    // decides which representable result is correct, not the estimate.
    uint seed = asuint(sqrt(square));
    if (seed >= 0x00800000u && seed < 0x7f7fffffu) {
        [loop] for (uint i = 0u; i < 3u; ++i) {
            if (!LegionRoundedSpeedAtLeast(square, asfloat(seed))) --seed;
            else if (LegionRoundedSpeedAtLeast(square, asfloat(seed + 1u))) ++seed;
            else return asfloat(seed);
        }
    }
    // Range of sqrt of any nonzero finite binary32, also covering a
    // nonconforming estimate. Terminate in no more than 31 comparisons.
    uint lo = 0x1a000000u, hi = 0x5f800000u;
    [loop] while (lo < hi) {
        const uint m = lo + ((hi - lo + 1u) >> 1u);
        if (LegionRoundedSpeedAtLeast(square, asfloat(m))) lo = m;
        else hi = m - 1u;
    }
    return asfloat(lo);
}

float LegionMotorDivide(float numerator, float denominator) {
    if (numerator == 0.0f) return 0.0f;
    uint resultBits;
    if (LegionBodyTryRoundShareU32Rne(asuint(numerator), asuint(denominator), resultBits)) return asfloat(resultBits);
    // The engine's nonnormal/out-of-contract behavior is not changed here.
    return numerator / denominator;
}

float2 LegionRequestedGroundDirection(float2 requested, float2 fallback, float desiredSpeed) {
    // This precedes the native obstacle-steering state machine, if enabled.
    // The fallback is already the actor's XZ forward, not a global axis.
    if (!(desiredSpeed > 0.001f)) return float2(0.0f, 0.0f);
    const float square = LegionVelocityLengthSq(requested);
    if (!LegionVelocityFinite(square) || square <= 1.0e-6f) return fallback;
    precise float inverseLength = 1.0f / sqrt(square);
    precise float2 direction = requested * inverseLength;
    return direction;
}

LegionGroundVelocityStep PrepareLegionGroundVelocity(LegionGroundVelocityRequest req) {
    LegionGroundVelocityStep outStep = (LegionGroundVelocityStep)0;
    // req.direction and req.desiredSpeed are the actual post-steering inputs;
    // don't renormalize that result or clamp the already-selected simulation dt.
    const float desiredSpeed = LegionVelocityNonnegativeSpeed(req.desiredSpeed);
    precise float2 desiredVelocity = req.direction * desiredSpeed;
    precise float2 velocityDelta = desiredVelocity - req.velocity;
    const float velocityDeltaLength = LegionRoundedMotorSqrt(LegionVelocityFloor(0.0f, LegionVelocityLengthSq(velocityDelta)));
    const float currentSquare = LegionVelocityFloor(0.0f, LegionVelocityLengthSq(req.velocity));
    precise float alignment = desiredVelocity.x * req.velocity.x + desiredVelocity.y * req.velocity.y;
    const bool braking = LegionRoundedSpeedAtLeast(currentSquare, desiredSpeed) ||
        (desiredSpeed > 0.001f && alignment < 0.0f &&
            LegionRoundedSpeedAtLeast(currentSquare, asfloat(asuint(0.001f) + 1u)));
    precise float authoredResponse = braking
        ? req.braking * LegionVelocityFloor(0.0f, req.brakingScale)
        : req.acceleration * LegionVelocityFloor(0.0f, req.accelerationScale);
    const float response = LegionVelocityFloor(0.1f, authoredResponse);
    precise float maxVelocityDelta = response * req.dt;

    precise float2 velocity = desiredVelocity;
    if (!(velocityDeltaLength <= maxVelocityDelta || velocityDeltaLength <= 1.0e-5f)) {
        // Avoid the divide in the snapping branch and keep mul and add in
        // separate operations, as the CPU ScaleFloat3 then AddFloat3.
        precise float ratio = LegionMotorDivide(maxVelocityDelta, velocityDeltaLength);
        precise float2 change = velocityDelta * ratio;
        velocity = req.velocity + change;
    }
    if (desiredSpeed <= 0.001f && LegionVelocityLengthSq(velocity) <= 0.02f * 0.02f) velocity = 0.0f;

    precise float2 displacement = velocity * req.dt;
    float displacementLength = sqrt(LegionVelocityFloor(0.0f, LegionVelocityLengthSq(displacement)));
    const bool limited = LegionVelocityFinite(req.maxTravelDistance) && req.maxTravelDistance >= 0.0f;
    if (limited && displacementLength > req.maxTravelDistance && displacementLength > 1.0e-5f) {
        precise float scale = req.maxTravelDistance / displacementLength;
        displacement = displacement * scale;
        // The native threshold tests use the requested cap, not the length
        // recalculated after the float component multiplications above.
        displacementLength = req.maxTravelDistance;
    }

    outStep.desiredVelocity = desiredVelocity;
    outStep.velocity = velocity;
    outStep.displacement = displacement;
    outStep.displacementLength = displacementLength;
    outStep.limitedTravel = limited ? 1u : 0u;
    return outStep;
}

float2 ApplyLegionGroundVelocityContact(float2 velocity, uint hit, uint startPenetrating,
    float distance, float3 normal, float penetrationDepth) {
    // Only the solver's actual motion-segment hits are replayed in their
    // source order. An unobstructed segment is not a contact or a reset.
    if (hit == 0u) return velocity;
    if (startPenetrating != 0u || !LegionVelocityFinite(distance) || distance < 0.0f ||
        !LegionVelocityFinite(penetrationDepth) || penetrationDepth < 0.0f ||
        !LegionVelocityFinite(normal.x) || !LegionVelocityFinite(normal.y) || !LegionVelocityFinite(normal.z) ||
        abs(normal.y) > 0.0001f) return float2(0.0f, 0.0f);

    // KinematicFallback supplies exact axes. Scale generic directions first
    // to match the range of the CPU double hypot when rejecting tiny normals,
    // without overflowing in FP32 or requiring the optional DX12 FP64 cap.
    const float2 raw = normal.xz;
    const float largest = max(abs(raw.x), abs(raw.y));
    if (!(largest > 0.0f)) return float2(0.0f, 0.0f);
    precise float2 scaled = raw / largest;
    const float scaledLength = sqrt(LegionVelocityLengthSq(scaled));
    if (!(largest > 1.0e-6f / scaledLength)) return float2(0.0f, 0.0f);
    precise float2 unit = scaled * (1.0f / scaledLength);
    precise float inward = velocity.x * unit.x + velocity.y * unit.y;
    if (inward < 0.0f) {
        precise float2 remove = unit * inward;
        precise float2 projected = velocity - remove;
        return projected;
    }
    return velocity;
}

float2 FinishLegionGroundVelocity(float2 velocity, uint limitedTravel, float maxTravelDistance, float pathMeters) {
    precise float arrived = pathMeters + 0.001f;
    return limitedTravel != 0u && maxTravelDistance <= arrived ? float2(0.0f, 0.0f) : velocity;
}

#endif

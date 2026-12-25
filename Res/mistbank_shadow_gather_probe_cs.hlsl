#define SHADOW_RECEIVER_GATHER_SOFT 1
#include "shadow_receiver_plane.hlsli"

Texture2DArray ProbeShadow : register(t0);
SamplerState ProbeWrapSampler : register(s0);
RWByteAddressBuffer ProbeResults : register(u0);

static const uint kInteriorCases = 1024u;
static const uint kCasesPerCascade = 1152u;
static const uint kBytesPerCase = 48u;

// Independent data reference. Do not share Gather's coordinate, swizzle or
// sampler address mode; compare against the explicit Load/white contract.
float ReadReferenceDepth(int2 p, uint slice, uint2 size) {
    return any(p < 0) || any(p >= int2(size))
        ? 1.0f : ProbeShadow.Load(int4(p, int(slice), 0)).r;
}

float2 InteriorUv(uint index, uint slice, uint2 size) {
    // Cover 32 x 32 spatial strata in every real cascade. The fractional
    // cases bracket an integer footprint switch closer than a sampler's
    // 1/256-texel address precision, while remaining representable at 2048.
    const uint2 stratum = uint2(index & 31u, index >> 5u);
    const uint2 span = size - 1u;
    const uint2 lo = (stratum * span) >> 5u;
    const uint2 hi = max(lo + 1u, ((stratum + 1u) * span) >> 5u);
    const uint scramble = (index + 1u + slice * kInteriorCases) * 747796405u + 2891336453u;
    const uint2 offset = uint2(scramble ^ (scramble >> 15u), (scramble >> 10u) ^ (scramble << 9u));
    const uint2 baseTexel = min(lo + offset % (hi - lo), size - 2u);
    const float epsilon = 1.0f / 2048.0f;
    const uint phase = index & 7u;
    float2 fraction = float2(0.231f, 0.713f);
    if (phase == 1u) fraction = float2(epsilon, 0.713f);
    if (phase == 2u) fraction = float2(1.0f - epsilon, 0.317f);
    if (phase == 3u) fraction = float2(0.337f, epsilon);
    if (phase == 4u) fraction = float2(0.589f, 1.0f - epsilon);
    if (phase == 5u) fraction = float2(0.0f, 0.671f);
    if (phase == 6u) fraction = float2(0.293f, 0.0f);
    if (phase == 7u) fraction = float2(1.0f - epsilon, epsilon);
    return (float2(baseTexel) + 0.5f + fraction) / float2(size);
}

float2 EdgeUv(uint index, uint2 size) {
    // Four walls and four corners. The first three positions put a border
    // and an in-range texel in the same filter; the last is fully outside.
    const uint side = index >> 4u;
    const uint lane = index & 15u;
    const uint phase = lane >> 2u;
    const float inset = phase == 0u ? 0.25f : phase == 1u ? (1.0f / 2048.0f) :
        phase == 2u ? (0.5f - 1.0f / 2048.0f) : -0.75f;
    const float2 extent = float2(size);
    const float t = (float(lane) + 0.5f) / 16.0f;
    if (side == 0u) return float2(inset / extent.x, t);
    if (side == 1u) return float2(1.0f - inset / extent.x, t);
    if (side == 2u) return float2(t, inset / extent.y);
    if (side == 3u) return float2(t, 1.0f - inset / extent.y);
    const float2 corner = float2((side - 4u) & 1u, (side - 4u) >> 1u);
    return lerp(inset / extent, 1.0f - inset / extent, corner);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint width, height, layers;
    ProbeShadow.GetDimensions(width, height, layers);
    if (id.x >= kCasesPerCascade || id.z >= 3u || id.z >= layers || width < 2u || height < 2u) return;
    const uint2 size = uint2(width, height);
    const bool interior = id.x < kInteriorCases;
    const uint edgeIndex = interior ? 0u : id.x - kInteriorCases;
    const float2 uv = interior ? InteriorUv(id.x, id.z, size) : EdgeUv(edgeIndex, size);
    // Reconstruct exactly the integer footprint chosen from the submitted UV,
    // not the desired generator cell (float round-trip matters at seams).
    const int2 baseTexel = int2(floor(uv * float2(size) - 0.5f));
    const float4 scalarDepths = float4(
        ReadReferenceDepth(baseTexel, id.z, size),
        ReadReferenceDepth(baseTexel + int2(1, 0), id.z, size),
        ReadReferenceDepth(baseTexel + int2(0, 1), id.z, size),
        ReadReferenceDepth(baseTexel + int2(1, 1), id.z, size));
    const bool inBounds = all(baseTexel >= 0) && all(baseTexel + 1 < int2(size));
    // A wrong fixture dimension or classification leaves a missing tag,
    // rather than treating an untested interior sample as a border success.
    if (interior != inBounds) return;
    float4 gatherDepths = scalarDepths; // Edge rows exercise actual scalar fallback, not raw Gather.
    if (inBounds) gatherDepths = ShadowReceiverGatherFootprint(ProbeShadow, ProbeWrapSampler, baseTexel, id.z, size);
    const float minDepth = min(min(scalarDepths.x, scalarDepths.y), min(scalarDepths.z, scalarDepths.w));
    const float maxDepth = max(max(scalarDepths.x, scalarDepths.y), max(scalarDepths.z, scalarDepths.w));
    float compareDepth = (minDepth + maxDepth) * 0.5f;
    const bool equalTexel = interior && ((id.x & 7u) == 0u);
    const bool rejectWhite = !interior && ((edgeIndex & 3u) == 2u);
    float2 gradient = float2(size) * float2(0.001778125f, -0.0023125f);
    if ((id.x & 8u) != 0u) gradient = -gradient;
    if (equalTexel) {
        compareDepth = scalarDepths[(id.x >> 3u) & 3u];
        gradient = 0.0f;
    } else if (!interior) {
        const uint kind = edgeIndex & 3u;
        compareDepth = kind == 0u ? asfloat(0x3f7fffffu) :
            kind == 1u ? 1.0f : kind == 2u ? asfloat(0x3f800001u) : 1.0f;
        if (kind != 3u) gradient = 0.0f;
    }
    const float scalarVisibility = ShadowReceiverBilinearPCF(ProbeShadow, uv, id.z, size, compareDepth, gradient);
    const float gatherVisibility = ShadowReceiverBilinearGather(ProbeShadow, ProbeWrapSampler, uv, id.z, size, compareDepth, gradient);
    const uint flatIndex = id.x + id.z * kCasesPerCascade;
    const uint baseOffset = flatIndex * kBytesPerCase;
    const uint flags = (interior ? 1u : 2u) | (rejectWhite ? 4u : 0u) | (equalTexel ? 8u : 0u);
    ProbeResults.Store2(baseOffset, uint2(flatIndex + 1u, flags));
    ProbeResults.Store4(baseOffset + 8u, asuint(scalarDepths));
    ProbeResults.Store4(baseOffset + 24u, asuint(gatherDepths));
    ProbeResults.Store2(baseOffset + 40u, uint2(asuint(scalarVisibility), asuint(gatherVisibility)));
}

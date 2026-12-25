#ifndef SHADOW_RECEIVER_PLANE_HLSLI
#define SHADOW_RECEIVER_PLANE_HLSLI

// World-position derivatives are evaluated before alpha discard/cascade flow.
// Project them explicitly so adjacent pixels cannot select different matrices.
float2 ShadowReceiverDepthGradient(float4 lightClip, float4 lightDdx, float4 lightDdy) {
    if (!all(isfinite(lightClip)) || !all(isfinite(lightDdx)) || !all(isfinite(lightDdy)) || abs(lightClip.w) < 1e-20f) return 0.0f;
    float3 ndc = lightClip.xyz / lightClip.w;
    float3 dx = (lightDdx.xyz - ndc * lightDdx.w) / lightClip.w;
    float3 dy = (lightDdy.xyz - ndc * lightDdy.w) / lightClip.w;
    float2 uvDx = dx.xy * float2(0.5f, -0.5f);
    float2 uvDy = dy.xy * float2(0.5f, -0.5f);
    float scale = max(max(abs(uvDx.x), abs(uvDx.y)), max(abs(uvDy.x), abs(uvDy.y)));
    if (!isfinite(scale) || scale < 1e-20f) return 0.0f;
    // Dimensionless determinant: valid distant/small triangles are not rejected
    // merely because their shadow UV derivatives are small in world units.
    float2 a = uvDx / scale;
    float2 b = uvDy / scale;
    float determinant = a.x * b.y - a.y * b.x;
    if (!isfinite(determinant) || abs(determinant) < 1e-6f) return 0.0f;
    float zDx = dx.z / scale;
    float zDy = dy.z / scale;
    float2 gradient = float2(b.y * zDx - a.y * zDy, a.x * zDy - b.x * zDx) / determinant;
    return all(isfinite(gradient)) ? gradient : float2(0.0f, 0.0f);
}

float ShadowReceiverTapDepth(float centerDepth, float2 gradient, float2 offsetUv) {
    // Signed plane depth, NOT a larger constant bias or a clamped absolute bias.
    return centerDepth + dot(gradient, offsetUv);
}

float2 ShadowReceiverTexelUv(float2 texel, float2 mapSize) {
    return (texel + 0.5f) / mapSize;
}

float ShadowReceiverBilinearWeight(float2 fraction, float2 corner) {
    float2 weight = lerp(1.0f - fraction, fraction, corner);
    return weight.x * weight.y;
}

float ShadowReceiverCompareTexel(Texture2DArray shadowMap, int2 texel, uint cascade,
    uint2 mapSize, float2 sampleUv, float sampleDepth, float2 gradient) {
    // Load has a zero out-of-bounds value, unlike our white comparison border.
    // Preserve white depth=1 border, INCLUDING references beyond the far plane.
    float2 texelUv = ShadowReceiverTexelUv(float2(texel), float2(mapSize));
    float referenceDepth = ShadowReceiverTapDepth(sampleDepth, gradient, texelUv - sampleUv);
    float storedDepth = 1.0f;
    if (all(texel >= 0) && all(texel < int2(mapSize))) {
        storedDepth = shadowMap.Load(int4(texel, (int)cascade, 0)).r;
    }
    return referenceDepth <= storedDepth ? 1.0f : 0.0f;
}

float ShadowReceiverBilinearPCF(Texture2DArray shadowMap, float2 uv, uint cascade,
    uint2 mapSize, float compareDepth, float2 gradient) {
    // Hardware linear SampleCmp shares ONE comparison depth across its 2x2
    // footprint. Correcting only the outer PCF tap still leaves phase-dependent
    // self-shadow stripes. Compare each texel at its own signed plane depth,
    // then reconstruct the same bilinear weights (not filtered raw depth).
    float2 texelPosition = uv * float2(mapSize) - 0.5f;
    int2 baseTexel = int2(floor(texelPosition));
    float2 fraction = frac(texelPosition);
    float result = 0.0f;
    [unroll]
    for (int y = 0; y <= 1; ++y) {
        [unroll]
        for (int x = 0; x <= 1; ++x) {
            int2 corner = int2(x, y);
            result += ShadowReceiverBilinearWeight(fraction, float2(corner)) *
                ShadowReceiverCompareTexel(shadowMap, baseTexel + corner, cascade,
                    mapSize, uv, compareDepth, gradient);
        }
    }
    return result;
}

#if defined(SHADOW_RECEIVER_GATHER_SOFT)
float4 ShadowReceiverGatherFootprint(Texture2DArray shadowMap, SamplerState rawSampler, int2 baseTexel,
    uint cascade, uint2 mapSize) {
    // Direct3D GatherRed is lower-left/right then upper-right/left.
    const float2 gatherUv = (float2(baseTexel) + 1.0f) / float2(mapSize);
    return shadowMap.GatherRed(rawSampler, float3(gatherUv, float(cascade))).wzxy;
}

float ShadowReceiverBilinearGather(Texture2DArray shadowMap, SamplerState rawSampler, float2 uv, uint cascade,
    uint2 mapSize, float compareDepth, float2 gradient) {
    const float2 texelPosition = uv * float2(mapSize) - 0.5f;
    const int2 baseTexel = int2(floor(texelPosition));
    // The material sampler may wrap. Keep the original white border and its
    // per-texel signed depth comparison whenever a footprint crosses an edge.
    [branch]
    if (any(baseTexel < 0) || any(baseTexel + 1 >= int2(mapSize))) {
        return ShadowReceiverBilinearPCF(shadowMap, uv, cascade, mapSize, compareDepth, gradient);
    }
    // Address the middle of the already selected integer footprint so the
    // sampler's subtexel rounding cannot choose a different pair near a seam.
    const float4 depths = ShadowReceiverGatherFootprint(shadowMap, rawSampler, baseTexel, cascade, mapSize);
    const float2 fraction = frac(texelPosition);
    float result = 0.0f;
    [unroll]
    for (int y = 0; y <= 1; ++y) {
        [unroll]
        for (int x = 0; x <= 1; ++x) {
            const int2 corner = int2(x, y);
            const float2 texelUv = ShadowReceiverTexelUv(float2(baseTexel + corner), float2(mapSize));
            const float referenceDepth = ShadowReceiverTapDepth(compareDepth, gradient, texelUv - uv);
            result += ShadowReceiverBilinearWeight(fraction, float2(corner)) *
                (referenceDepth <= depths[y * 2 + x] ? 1.0f : 0.0f);
        }
    }
    return result;
}
#define SHADOW_SOFT_BILINEAR(shadowMap, uv, cascade, mapSize, depth, gradient) \
    ShadowReceiverBilinearGather(shadowMap, rawSampler, uv, cascade, mapSize, depth, gradient)
#else
#define SHADOW_SOFT_BILINEAR(shadowMap, uv, cascade, mapSize, depth, gradient) \
    ShadowReceiverBilinearPCF(shadowMap, uv, cascade, mapSize, depth, gradient)
#endif

// Fixed shadow-space pattern keeps the filter coherent with the world texel grid.
static const float2 ShadowDisk[8] = {
    float2(1.0f, 0.0f), float2(0.707107f, 0.707107f),
    float2(0.0f, 1.0f), float2(-0.707107f, 0.707107f),
    float2(-1.0f, 0.0f), float2(-0.707107f, -0.707107f),
    float2(0.0f, -1.0f), float2(0.707107f, -0.707107f)
};

float ShadowReceiverBlockerGap(Texture2DArray shadowMap, int2 texel, uint cascade,
    uint2 mapSize, float2 uv, float compareDepth, float2 gradient) {
    if (any(texel < 0) || any(texel >= int2(mapSize))) return 0.0f;
    const float2 tapUv = ShadowReceiverTexelUv(float2(texel), float2(mapSize));
    const float sampleDepth = ShadowReceiverTapDepth(compareDepth, gradient, tapUv - uv);
    const float storedDepth = shadowMap.Load(int4(texel, (int)cascade, 0)).r;
    return storedDepth < 1.0f ? max(sampleDepth - storedDepth, 0.0f) : 0.0f;
}

float ShadowReceiverContactHardening(Texture2DArray shadowMap, float2 uv, uint cascade,
    uint2 mapSize, float compareDepth, float2 gradient, float4x4 lightViewProjection, float radiusScale
#if defined(SHADOW_RECEIVER_GATHER_SOFT)
    , SamplerState rawSampler
#endif
) {
    // The CSM projection is orthographic. Its depth is linear along the sun ray.
    // Penumbra in world units = blocker/receiver separation * tan(sun angular radius).
    // Matrix row norms convert that world separation to shadow UV in this cascade.
    const float2 uvPerMeter = 0.5f * float2(length(lightViewProjection[0].xyz), length(lightViewProjection[1].xyz));
    const float depthPerMeter = max(length(lightViewProjection[2].xyz), 1e-6f);
    // A one degree effective source radius gives room for visible soft shadows
    // in today's outdoor scenes. Limit the footprint to bound GPU work at seams.
    const float tanSunRadius = 0.017455f;
    const float maxRadiusTexels = 4.0f;
    const float minRadiusTexels = clamp(0.65f * radiusScale, 0.25f, 1.0f);
    const float2 inverseSize = rcp(float2(mapSize));

    float center = SHADOW_SOFT_BILINEAR(shadowMap, uv, cascade, mapSize, compareDepth, gradient);
    const float centerGap = ShadowReceiverBlockerGap(shadowMap, int2(uv * float2(mapSize)),
        cascade, mapSize, uv, compareDepth, gradient);
    float gapSum = centerGap;
    float blockerCount = centerGap > 0.0f ? 1.0f : 0.0f;
    [unroll]
    for (int tap = 0; tap < 8; ++tap) {
        // Alternate two radii to cover both the inner and the outer search.
        const float searchRadius = (tap & 1) ? maxRadiusTexels : 1.5f;
        const float2 searchUv = uv + ShadowDisk[tap] * searchRadius * inverseSize;
        const float gap = ShadowReceiverBlockerGap(shadowMap, int2(floor(searchUv * float2(mapSize))),
            cascade, mapSize, uv, compareDepth, gradient);
        gapSum += gap;
        blockerCount += gap > 0.0f ? 1.0f : 0.0f;
    }
    [branch]
    if (blockerCount > 0.0f) {
        const float penumbraMeters = (gapSum / blockerCount) / depthPerMeter * tanSunRadius;
        const float2 radiusUv = clamp(penumbraMeters * uvPerMeter,
            minRadiusTexels * inverseSize, maxRadiusTexels * inverseSize);
        float visibility = center;
        [unroll]
        for (int tap = 0; tap < 8; ++tap) {
            const float2 offsetUv = ShadowDisk[tap] * radiusUv;
            visibility += SHADOW_SOFT_BILINEAR(shadowMap, uv + offsetUv, cascade,
                mapSize, ShadowReceiverTapDepth(compareDepth, gradient, offsetUv), gradient);
        }
        center = visibility / 9.0f;
    }
    return center;
}
#undef SHADOW_SOFT_BILINEAR

float SunAmbientProxyWeight(float3 geometricNormal, float3 lightDirection) {
    // Keep the existing artistic sun/ambient proxy only on sun-facing surfaces.
    // A back face's directional self-shadow is not sky/IBL occlusion evidence.
    return saturate(saturate(dot(geometricNormal, lightDirection)) * 1.8f);
}
#endif

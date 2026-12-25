#ifndef BLOOM_FILTER_HLSLI
#define BLOOM_FILTER_HLSLI

// The overlapping box footprint follows Jimenez's SIGGRAPH 2014 bloom.
// Source and results remain in scene-linear HDR.
float3 ReadBloomTexel(Texture2D source, SamplerState linearClamp, float2 uv, float2 offset)
{
    // Bound inputs to the representable range of the FP16 pyramid.
    return clamp(source.SampleLevel(linearClamp, uv + offset, 0).rgb, 0.0f, 65504.0f);
}

float BloomFireflyWeight(float3 color, float referenceLuminance)
{
    const float luma = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    return rcp(1.0f + luma / referenceLuminance);
}

float3 FilterBloom13(
    Texture2D source, SamplerState linearClamp, float2 uv, float2 texelSize,
    bool suppressFireflies, float referenceLuminance)
{
    const float3 outerTopLeft = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(-2.0f, -2.0f));
    const float3 outerTop = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(0.0f, -2.0f));
    const float3 outerTopRight = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(2.0f, -2.0f));
    const float3 outerLeft = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(-2.0f, 0.0f));
    const float3 center = ReadBloomTexel(source, linearClamp, uv, float2(0.0f, 0.0f));
    const float3 outerRight = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(2.0f, 0.0f));
    const float3 outerBottomLeft = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(-2.0f, 2.0f));
    const float3 outerBottom = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(0.0f, 2.0f));
    const float3 outerBottomRight = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(2.0f, 2.0f));
    const float3 innerTopLeft = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(-1.0f, -1.0f));
    const float3 innerTopRight = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(1.0f, -1.0f));
    const float3 innerBottomLeft = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(-1.0f, 1.0f));
    const float3 innerBottomRight = ReadBloomTexel(source, linearClamp, uv, texelSize * float2(1.0f, 1.0f));

    const float3 core = (innerTopLeft + innerTopRight + innerBottomLeft + innerBottomRight) * 0.25f;
    const float3 topLeft = (outerTopLeft + outerTop + outerLeft + center) * 0.25f;
    const float3 topRight = (outerTop + outerTopRight + center + outerRight) * 0.25f;
    const float3 bottomLeft = (outerLeft + center + outerBottomLeft + outerBottom) * 0.25f;
    const float3 bottomRight = (center + outerRight + outerBottom + outerBottomRight) * 0.25f;

    float coreWeight = 0.5f;
    float4 quadrantWeights = 0.125f;
    if (suppressFireflies) {
        coreWeight *= BloomFireflyWeight(core, referenceLuminance);
        quadrantWeights *= float4(
            BloomFireflyWeight(topLeft, referenceLuminance),
            BloomFireflyWeight(topRight, referenceLuminance),
            BloomFireflyWeight(bottomLeft, referenceLuminance),
            BloomFireflyWeight(bottomRight, referenceLuminance));
    }

    const float weightSum = coreWeight + dot(quadrantWeights, float4(1.0f, 1.0f, 1.0f, 1.0f));
    const float3 filtered = core * coreWeight
        + topLeft * quadrantWeights.x + topRight * quadrantWeights.y
        + bottomLeft * quadrantWeights.z + bottomRight * quadrantWeights.w;
    // Renormalization leaves coherent highlights and constant colors intact.
    return filtered / weightSum;
}

#endif

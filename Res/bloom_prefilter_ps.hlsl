/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
Texture2D t0 : register(t0);
SamplerState samplerStateLC : register(s0);

#include "bloom_filter.hlsli"

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors; // x=threshold, y=softKnee, z=stable filter
    float4 MaterialEmissiveFactor;
    float4 Reserved[1020];
};

struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
};

float3 BloomPrefilter(float3 color, float threshold, float softKnee) {
    float brightness = max(max(color.r, color.g), color.b);
    float knee = max(threshold * softKnee, 0.0001f);
    float soft = brightness - threshold + knee;
    soft = clamp(soft, 0.0f, 2.0f * knee);
    soft = soft * soft / (4.0f * knee + 0.0001f);
    float contribution = max(soft, brightness - threshold);
    contribution /= max(brightness, 0.0001f);
    return color * saturate(contribution);
}

float3 SampleLegacyTent(float2 uv, float2 texelSize) {
    float3 sum = 0.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2(-1.0f, -1.0f)).rgb * 1.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2( 0.0f, -1.0f)).rgb * 2.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2( 1.0f, -1.0f)).rgb * 1.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2(-1.0f,  0.0f)).rgb * 2.0f;
    sum += t0.Sample(samplerStateLC, uv).rgb * 4.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2( 1.0f,  0.0f)).rgb * 2.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2(-1.0f,  1.0f)).rgb * 1.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2( 0.0f,  1.0f)).rgb * 2.0f;
    sum += t0.Sample(samplerStateLC, uv + texelSize * float2( 1.0f,  1.0f)).rgb * 1.0f;
    return sum / 16.0f;
}

float4 main(PSInput input) : SV_TARGET {
    uint width = 1;
    uint height = 1;
    t0.GetDimensions(width, height);
    float2 texelSize = 1.0f / float2(max(width, 1), max(height, 1));
    float threshold = max(MaterialFactors.x, 0.0001f);
    float softKnee = saturate(MaterialFactors.y);
    float3 color;
    [branch]
    if (MaterialFactors.z > 0.5f) {
        color = FilterBloom13(t0, samplerStateLC, input.texcoord.xy, texelSize, true, max(1.0f, threshold));
    } else {
        color = SampleLegacyTent(input.texcoord.xy, texelSize);
    }
    return float4(BloomPrefilter(color, threshold, softKnee), 1.0f);
}

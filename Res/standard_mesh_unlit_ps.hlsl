/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 positionWS : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
};

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors;
    float4 MaterialEmissiveFactor;
    float4 Reserved[1020];
};

Texture2D AlbedoTexture : register(t3);
SamplerState samplerStateLR : register(s1);

ForwardLightingOutput main(PSInput input) {
    float4 albedo = AlbedoTexture.Sample(samplerStateLR, input.texcoord.xy) * MaterialBaseColorFactor;
    return MakeForwardLightingOutput(albedo, 0.0f);
}

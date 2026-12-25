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

float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

ForwardLightingOutput main(PSInput input) {
    float2 uv = input.texcoord.xy;
    float3 albedo = AlbedoTexture.Sample(samplerStateLR, uv).rgb * MaterialBaseColorFactor.rgb;
    float alpha = AlbedoTexture.Sample(samplerStateLR, uv).a * MaterialBaseColorFactor.a;

    float3 n = SafeNormalize(input.normal.xyz, float3(0.0f, 1.0f, 0.0f));
    float3 v = SafeNormalize(CameraPosition.xyz - input.positionWS.xyz, float3(0.0f, 0.0f, -1.0f));
    float3 l = normalize(float3(1.0f, 1.0f, -1.0f));
    float3 h = SafeNormalize(l + v, l);

    float ndotl = saturate(dot(n, l));
    float ndoth = saturate(dot(n, h));
    float specularStrength = max(MaterialFactors.x, 0.04f);
    float specularPower = MaterialFactors.y > 0.0f ? MaterialFactors.y * 128.0f : 32.0f;

    float3 ambient = albedo * 0.12f;
    float3 diffuse = albedo * ndotl;
    float3 specular = specularStrength * pow(ndoth, specularPower) * ndotl;
    float3 color = ambient + diffuse + specular + MaterialEmissiveFactor.rgb;
    return MakeForwardLightingOutput(float4(color, alpha), ambient);
}

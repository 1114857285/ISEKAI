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

TextureCube DiffuseIrradianceCubeMap : register(t0);
TextureCube PrefilteredColorCubeMap : register(t1);
Texture2D BRDFLUT : register(t2);
Texture2D AlbedoTexture : register(t3);
Texture2D AOTexture : register(t4);
Texture2D EmissiveTexture : register(t5);
Texture2D MetallicTexture : register(t6);
Texture2D NormalTexture : register(t7);
Texture2D RoughnessTexture : register(t8);
SamplerState samplerStateLC : register(s0);
SamplerState samplerStateLR : register(s1);

static const float PI = 3.14159265f;

float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float3 Mix(float3 startValue, float3 endValue, float percentage) {
    return startValue * (1.0f - percentage) + endValue * percentage;
}

float3 FresnelSchlick(float3 f0, float hDotV) {
    return f0 + (float3(1.0f, 1.0f, 1.0f) - f0) * pow(1.0f - hDotV, 5.0f);
}

float3 FresnelRoughness(float3 f0, float nDotV, float roughness) {
    float oneMinusRoughness = 1.0f - roughness;
    return f0 + (max(float3(oneMinusRoughness, oneMinusRoughness, oneMinusRoughness), f0) - f0) * pow(1.0f - nDotV, 5.0f);
}

float NormalDistributionGGX(float3 n, float3 h, float roughness) {
    float nDotH = saturate(dot(n, h));
    float r4 = pow(roughness, 4.0f);
    float denom = nDotH * nDotH * (r4 - 1.0f) + 1.0f;
    return r4 / max(PI * denom * denom, 0.0001f);
}

float GeometrySchlickGGX(float nDotX, float roughness) {
    float k = pow(roughness + 1.0f, 2.0f) / 8.0f;
    return nDotX / max(nDotX * (1.0f - k) + k, 0.0001f);
}

float3 GetNormal(PSInput input) {
    float3 normalTS = NormalTexture.Sample(samplerStateLR, input.texcoord.xy).xyz;
    normalTS = normalTS * 2.0f - float3(1.0f, 1.0f, 1.0f);
    normalTS = SafeNormalize(normalTS, float3(0.0f, 0.0f, 1.0f));

    float3 n = SafeNormalize(input.normal.xyz, float3(0.0f, 1.0f, 0.0f));
    float3 t = input.tangent - n * dot(n, input.tangent);
    t = SafeNormalize(t, abs(n.y) < 0.9f ? normalize(cross(float3(0.0f, 1.0f, 0.0f), n)) : normalize(cross(float3(1.0f, 0.0f, 0.0f), n)));
    float3 b = SafeNormalize(input.binormal, cross(n, t));
    float3x3 tangentToWorld = float3x3(t, b, n);
    return SafeNormalize(mul(normalTS, tangentToWorld), n);
}

ForwardLightingOutput main(PSInput input) {
    float2 uv = input.texcoord.xy;
    float3 n = GetNormal(input);
    float3 v = SafeNormalize(CameraPosition.xyz - input.positionWS.xyz, float3(0.0f, 0.0f, -1.0f));
    float3 l = normalize(float3(1.0f, 1.0f, -1.0f));
    float3 h = SafeNormalize(l + v, l);
    float3 r = SafeNormalize(reflect(-v, n), n);

    float3 albedo = AlbedoTexture.Sample(samplerStateLR, uv).rgb * MaterialBaseColorFactor.rgb;
    float roughness = RoughnessTexture.Sample(samplerStateLR, uv).r * MaterialFactors.y;
    roughness = clamp(roughness, 0.04f, 1.0f);
    float metallic = saturate(MetallicTexture.Sample(samplerStateLR, uv).r * MaterialFactors.x);
    float ao = AOTexture.Sample(samplerStateLR, uv).r;
    float3 emissive = EmissiveTexture.Sample(samplerStateLR, uv).rgb * MaterialEmissiveFactor.rgb;

    float3 f0 = Mix(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float nDotV = saturate(dot(n, v));
    float nDotL = saturate(dot(n, l));
    float hDotV = saturate(dot(h, v));

    float3 finalColor = float3(0.0f, 0.0f, 0.0f);
    if (nDotL > 0.0f) {
        float3 ks = FresnelSchlick(f0, hDotV);
        float3 kd = (float3(1.0f, 1.0f, 1.0f) - ks) * (1.0f - metallic);
        float d = NormalDistributionGGX(n, h, roughness);
        float g = GeometrySchlickGGX(nDotL, roughness) * GeometrySchlickGGX(nDotV, roughness);
        float3 diffuseColor = kd * albedo / PI;
        float3 specularColor = (d * ks * g) / max(4.0f * nDotL * nDotV, 0.0001f);
        finalColor += (diffuseColor + specularColor) * nDotL * 2.0f;
    }

    float3 ambientKs = FresnelRoughness(f0, nDotV, roughness);
    float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
    float3 diffuseLight = DiffuseIrradianceCubeMap.Sample(samplerStateLC, n).rgb;
    float3 ambientColor = ambientKd * diffuseLight * albedo;
    float3 indirectDiffuse = ambientColor * ao;
    float2 brdf = BRDFLUT.Sample(samplerStateLC, float2(nDotV, roughness)).rg;
    float3 prefilteredColor = PrefilteredColorCubeMap.SampleLevel(samplerStateLC, r, roughness * 4.0f).rgb;
    ambientColor += prefilteredColor * (f0 * brdf.x + brdf.y);
    finalColor += ambientColor * ao;

    return MakeForwardLightingOutput(float4(finalColor + emissive, MaterialBaseColorFactor.a), indirectDiffuse);
}

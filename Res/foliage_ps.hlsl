/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
struct FoliagePixelInput {
	float4 position : SV_POSITION;
	float3 texcoordBlade : TEXCOORD0;
	float3 positionWS : TEXCOORD1;
	float3 normalWS : TEXCOORD2;
	float3 tangentWS : TEXCOORD3;
	float3 bitangentWS : TEXCOORD4;
	float4 colorWind : COLOR0;
};

cbuffer FoliageFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
	float4 LightDirectionTime;
	float4 FoliageParams;
	float4 FoliageMaterialParams;
};

Texture2D FoliageColorTexture : register(t0);
Texture2D FoliageOpacityTexture : register(t1);
Texture2D FoliageNormalTexture : register(t2);
Texture2D FoliageRoughnessTexture : register(t3);
SamplerState FoliageSampler : register(s0);

float3 SafeNormalize(float3 value, float3 fallback) {
	return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float4 FoliageBladeUvRect(float seed) {
	const int index = min(8, (int)floor(frac(seed) * 9.0f));
	if (index == 0) return float4(0.028f, 0.065f, 0.101f, 0.930f);
	if (index == 1) return float4(0.140f, 0.065f, 0.192f, 0.930f);
	if (index == 2) return float4(0.200f, 0.065f, 0.300f, 0.930f);
	if (index == 3) return float4(0.330f, 0.065f, 0.385f, 0.930f);
	if (index == 4) return float4(0.407f, 0.065f, 0.500f, 0.930f);
	if (index == 5) return float4(0.530f, 0.065f, 0.585f, 0.930f);
	if (index == 6) return float4(0.620f, 0.065f, 0.709f, 0.930f);
	if (index == 7) return float4(0.719f, 0.065f, 0.790f, 0.930f);
	return float4(0.807f, 0.065f, 0.965f, 0.930f);
}

ForwardLightingOutput main(FoliagePixelInput input, bool isFrontFace : SV_IsFrontFace) {
	const float4 rect = FoliageBladeUvRect(input.texcoordBlade.z);
	const float2 atlasUv = lerp(rect.xy, rect.zw, input.texcoordBlade.xy);
	const float4 albedo = FoliageColorTexture.Sample(FoliageSampler, atlasUv);
	const float opacity = FoliageOpacityTexture.Sample(FoliageSampler, atlasUv).r;
	clip(opacity - FoliageParams.x);

	const float faceSign = isFrontFace ? 1.0f : -1.0f;
	const float3 baseNormal = SafeNormalize(input.normalWS * faceSign, float3(0.0f, 1.0f, 0.0f));
	const float3 tangent = SafeNormalize(input.tangentWS, float3(1.0f, 0.0f, 0.0f));
	const float3 bitangent = SafeNormalize(input.bitangentWS * faceSign, float3(0.0f, 0.0f, 1.0f));
	float3 tangentNormal = FoliageNormalTexture.Sample(FoliageSampler, atlasUv).xyz * 2.0f - 1.0f;
	tangentNormal.xy *= saturate(FoliageMaterialParams.x);
	tangentNormal.z = max(0.18f, tangentNormal.z);
	const float3 normal = SafeNormalize(tangent * tangentNormal.x + bitangent * tangentNormal.y + baseNormal * tangentNormal.z, baseNormal);
	const float3 lightDir = SafeNormalize(LightDirectionTime.xyz, float3(0.45f, 0.48f, -0.75f));
	const float3 viewDir = SafeNormalize(CameraPosition.xyz - input.positionWS, float3(0.0f, 0.0f, -1.0f));
	const float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	const float nDotL = saturate(dot(normal, lightDir));
	const float nDotH = saturate(dot(normal, halfDir));
	const float wrap = saturate((nDotL + 0.35f) / 1.35f);
	const float roughness = saturate(FoliageRoughnessTexture.Sample(FoliageSampler, atlasUv).r * 0.82f + 0.12f);
	const float topMask = saturate(1.0f - input.texcoordBlade.y);
	const float colorVariation = FoliageMaterialParams.w;
	const float3 rootTint = lerp(float3(0.78f, 0.88f, 0.58f), float3(0.52f, 0.62f, 0.30f), colorVariation);
	const float3 tipTint = lerp(float3(1.08f, 1.10f, 0.72f), float3(0.82f, 0.94f, 0.44f), colorVariation);
	const float3 base = albedo.rgb * input.colorWind.rgb * lerp(rootTint, tipTint, topMask);
	const float3 warmSun = float3(1.24f, 1.10f, 0.78f) * wrap * 0.74f;
	const float3 coolAmbient = float3(0.42f, 0.58f, 0.72f) * max(FoliageParams.z, 0.0f);
	const float backLight = pow(saturate(dot(-baseNormal, lightDir)), 1.35f) * FoliageMaterialParams.y;
	const float3 translucency = base * float3(0.80f, 1.02f, 0.38f) * backLight;
	const float specPower = lerp(48.0f, 10.0f, roughness);
	const float specular = pow(nDotH, specPower) * (1.0f - roughness) * FoliageMaterialParams.z * 0.12f;
	const float rim = pow(saturate(1.0f - dot(normal, viewDir)), 2.4f);
	const float3 color = base * (warmSun + coolAmbient) + translucency + float3(specular, specular, specular) + base * rim * 0.12f;
	return MakeForwardLightingOutput(float4(color, 1.0f), base * coolAmbient);
}

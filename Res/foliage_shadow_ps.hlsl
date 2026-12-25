/*
Interview Review Notes / 面接レビュー注釈
JP: Shadow shader は形状の読みやすさに影響します。AI visual validation では影による遮蔽も確認対象です。
EN: Shadow shader affects shape readability; AI visual validation also checks shadow occlusion.
Focus: shadow shader.
*/
struct FoliageShadowPixelInput {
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

void main(FoliageShadowPixelInput input) {
	const float4 rect = FoliageBladeUvRect(input.texcoordBlade.z);
	const float2 atlasUv = lerp(rect.xy, rect.zw, input.texcoordBlade.xy);
	const float opacity = FoliageOpacityTexture.Sample(FoliageSampler, atlasUv).r;
	clip(opacity - FoliageParams.x);
}

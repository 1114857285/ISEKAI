/*
Interview Review Notes / 面接レビュー注釈
JP: Shadow shader は形状の読みやすさに影響します。AI visual validation では影による遮蔽も確認対象です。
EN: Shadow shader affects shape readability; AI visual validation also checks shadow occlusion.
Focus: shadow shader.
*/
struct ShadowViewerVSOut {
	float4 position : SV_POSITION;
	float2 uv : TEXCOORD0;
};

cbuffer ShadowViewerConstants : register(b0) {
	float CascadeIndex;
	float Contrast;
	float NearDepth;
	float FarDepth;
};

Texture2DArray<float> ShadowMap : register(t0);
SamplerState PointClampSampler : register(s0);

float4 main(ShadowViewerVSOut input) : SV_TARGET {
	const float depth = ShadowMap.SampleLevel(PointClampSampler, float3(input.uv, CascadeIndex), 0.0f);
	const float normalized = saturate((depth - NearDepth) / max(FarDepth - NearDepth, 0.0001f));
	const float view = pow(saturate(1.0f - normalized), 1.0f / max(Contrast, 0.1f));
	const float border = step(input.uv.x, 0.01f) + step(input.uv.y, 0.01f) + step(0.99f, input.uv.x) + step(0.99f, input.uv.y);
	float3 color = lerp(float3(view, view, view), float3(1.0f, 0.82f, 0.18f), saturate(border));
	return float4(color, 0.88f);
}

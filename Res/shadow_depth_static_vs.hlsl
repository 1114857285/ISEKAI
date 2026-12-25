/*
Interview Review Notes / 面接レビュー注釈
JP: Shadow shader は形状の読みやすさに影響します。AI visual validation では影による遮蔽も確認対象です。
EN: Shadow shader affects shape readability; AI visual validation also checks shadow occlusion.
Focus: shadow shader.
*/
struct ShadowStaticVertex {
	float4 position : POSITION;
};

cbuffer ShadowFrameConstants : register(b0) {
	float4x4 LightViewProjection;
	float4 LightDirection;
	float4 ShadowParams;
};

cbuffer ShadowObjectConstants : register(b1) {
	float4x4 WorldMatrix;
};

float4 main(ShadowStaticVertex input) : SV_POSITION {
	float4 worldPosition = mul(WorldMatrix, float4(input.position.xyz, 1.0f));
	return mul(LightViewProjection, worldPosition);
}

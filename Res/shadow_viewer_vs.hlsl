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

ShadowViewerVSOut main(uint vertexId : SV_VertexID) {
	float2 positions[3] = {
		float2(-1.0f, -1.0f),
		float2(-1.0f,  3.0f),
		float2( 3.0f, -1.0f)
	};
	ShadowViewerVSOut output;
	output.position = float4(positions[vertexId], 0.0f, 1.0f);
	output.uv = positions[vertexId] * float2(0.5f, -0.5f) + float2(0.5f, 0.5f);
	return output;
}

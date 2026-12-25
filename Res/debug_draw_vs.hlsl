/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct DebugDrawVertex {
	float3 position : POSITION;
	float4 color : COLOR;
};

struct DebugDrawVertexOutput {
	float4 position : SV_POSITION;
	float4 color : COLOR;
};

cbuffer DebugDrawConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
};

DebugDrawVertexOutput main(DebugDrawVertex input) {
	DebugDrawVertexOutput output;
	float4 worldPosition = float4(input.position, 1.0f);
	float4 viewPosition = mul(ViewMatrix, worldPosition);
	output.position = mul(ProjectionMatrix, viewPosition);
	output.color = input.color;
	return output;
}

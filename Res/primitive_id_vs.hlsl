/*
Interview Review Notes
JP: P8R+ の ID バッファ用頂点シェーダです。最終画面ではなく、AI が ROI 内の物体を追跡するための証拠を書きます。
EN: P8R+ ID-buffer vertex shader. It supports AI ROI attribution evidence, not the final visible color.
*/
struct PrimitiveVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float4 tangent : TANGENT;
	float2 texcoord : TEXCOORD0;
};

struct PrimitiveIdVertexOutput {
	float4 position : SV_POSITION;
};

cbuffer PrimitiveFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
};

cbuffer PrimitiveIdObjectConstants : register(b1) {
	float4x4 WorldMatrix;
	float4 Ids;
};

PrimitiveIdVertexOutput main(PrimitiveVertex input) {
	PrimitiveIdVertexOutput output;
	float4 worldPosition = mul(WorldMatrix, float4(input.position, 1.0f));
	float4 viewPosition = mul(ViewMatrix, worldPosition);
	output.position = mul(ProjectionMatrix, viewPosition);
	return output;
}

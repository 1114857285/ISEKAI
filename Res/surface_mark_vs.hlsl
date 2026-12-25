struct SurfaceMarkInstance {
	float4 centerRadius;
	float4 colorOpacity;
	float4 params;
	float4 shape;
	float4 clipRect;
};

StructuredBuffer<SurfaceMarkInstance> SurfaceMarks : register(t2);

cbuffer SurfaceMarkFrameConstants : register(b0) {
	float4x4 ViewProjection;
	float4x4 InvProjection;
	float4x4 InvView;
	float4 ScreenParams;
};

struct SurfaceMarkVertexOutput {
	float4 position : SV_POSITION;
	nointerpolation float4 centerRadius : TEXCOORD0;
	nointerpolation float4 colorOpacity : COLOR0;
	nointerpolation float4 params : TEXCOORD1;
	nointerpolation float4 shape : TEXCOORD2;
};

static const float2 kQuadCorners[6] = {
	float2(0.0f, 0.0f),
	float2(1.0f, 0.0f),
	float2(1.0f, 1.0f),
	float2(0.0f, 0.0f),
	float2(1.0f, 1.0f),
	float2(0.0f, 1.0f)
};

SurfaceMarkVertexOutput main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID) {
	SurfaceMarkInstance mark = SurfaceMarks[instanceId];
	SurfaceMarkVertexOutput output;
	float2 corner = kQuadCorners[vertexId];
	float2 ndc = lerp(mark.clipRect.xy, mark.clipRect.zw, corner);
	// Coverage is screen-space and therefore cannot be cut open by the camera near
	// plane. The pixel shader still reconstructs and classifies the real ground.
	output.position = float4(ndc, 0.0f, 1.0f);
	output.centerRadius = mark.centerRadius;
	output.colorOpacity = mark.colorOpacity;
	output.params = mark.params;
	output.shape = mark.shape;
	return output;
}

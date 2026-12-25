/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct TerrainVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 texcoord : TEXCOORD0;
	float4 layerWeights : BLENDWEIGHT0;
};

struct TerrainVertexOutput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float4 layerWeights : TEXCOORD2;
};

cbuffer TerrainFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
	float4 EnvironmentLightingParams;
	float4 ReflectionProbeCenter;
	float4 ReflectionProbeExtents;
	float4 PointLightPositionRadius[16];
	float4 PointLightColorIntensity[16];
	float4 PointLightParams;
	float4 FixtureRoomMin[16], FixtureRoomMax[16];
	float4 FixtureBlockerMin[384], FixtureBlockerMax[384];
	float4 FixtureBounce[768];
	float4 FixtureReceiverMin[256], FixtureReceiverMax[256];
};

cbuffer TerrainObjectConstants : register(b1) {
	float4x4 WorldMatrix;
	float4x4 NormalWorldMatrix;
	float4 LayerColor0;
	float4 LayerColor1;
	float4 LayerColor2;
	float4 LayerColor3;
	float4 LayerMaterial0;
	float4 LayerMaterial1;
	float4 LayerMaterial2;
	float4 LayerMaterial3;
	float4 LayerExtra0;
	float4 LayerExtra1;
	float4 LayerExtra2;
	float4 LayerExtra3;
	float4 LayerHeightStrengths;
	float4 MaterialFactors;
	float4 ParallaxParams;
	float4 VertexRoadDetail;
};

TerrainVertexOutput main(TerrainVertex input) {
	TerrainVertexOutput output;
	float4 worldPosition = mul(WorldMatrix, float4(input.position, 1.0f));
	float4 viewPosition = mul(ViewMatrix, worldPosition);
	output.position = mul(ProjectionMatrix, viewPosition);
	output.positionWS = worldPosition.xyz;
	output.normalWS = normalize(mul(NormalWorldMatrix, float4(input.normal, 0.0f)).xyz);
	output.texcoord = input.texcoord;
	output.layerWeights = input.layerWeights;
	return output;
}

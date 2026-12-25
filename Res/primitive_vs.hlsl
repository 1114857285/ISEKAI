/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct PrimitiveVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float4 tangent : TANGENT;
	float2 texcoord : TEXCOORD0;
};

struct PrimitiveVertexOutput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float3 localPosition : TEXCOORD2;
	float4 material : TEXCOORD3;
	float4 textureTransform : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 textureUvClampRect : TEXCOORD6;
	float4 surfaceStain : TEXCOORD7;
	float4 color : COLOR0;
};

cbuffer PrimitiveFrameConstants : register(b0) {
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

cbuffer PrimitiveObjectConstants : register(b1) {
	float4x4 WorldMatrix;
	float4x4 NormalWorldMatrix;
	float4 BaseColor;
	float4 MaterialFactors;
	float4 TextureTransform;
	float4 TextureUvClampRect;
	float4 SurfaceStain;
};

PrimitiveVertexOutput main(PrimitiveVertex input) {
	PrimitiveVertexOutput output;
	float4 worldPosition = mul(WorldMatrix, float4(input.position, 1.0f));
	float4 viewPosition = mul(ViewMatrix, worldPosition);
	output.position = mul(ProjectionMatrix, viewPosition);
	output.positionWS = worldPosition.xyz;
	output.normalWS = normalize(mul(NormalWorldMatrix, float4(input.normal, 0.0f)).xyz);
	output.tangentWS = float4(normalize(mul(NormalWorldMatrix, float4(input.tangent.xyz, 0.0f)).xyz), input.tangent.w);
	output.texcoord = input.texcoord;
	output.localPosition = input.position;
	output.material = MaterialFactors;
	output.textureTransform = TextureTransform;
	output.textureUvClampRect = TextureUvClampRect;
	output.surfaceStain = SurfaceStain;
	output.color = BaseColor;
	return output;
}

#ifndef SNOW_TESSELLATION_SHARED_HLSLI
#define SNOW_TESSELLATION_SHARED_HLSLI

cbuffer SnowFrameConstants : register(b0) {
	// Raw DirectX row matrices in the upload become default HLSL columns.
	float4x4 SnowProjection;
	float4x4 SnowView;
	float4 SnowCamera;
	float4 SnowBounds; // min xz, extent xz
	float4 SnowSurface; // top Y, reciprocal sample spacing X/Z, unused
	uint4 SnowGridAndPatchCounts; // samples X/Z, patches X/Z
	float4 SnowSun; // direction xyz, shadow strength
	float4 SnowLighting; // indirect exposure scale, direct exposure scale, light count, point strength
	float4x4 SnowShadowMatrices[4];
	float4 SnowShadowParams;
	float4 SnowShadowSplits;
	float4 SnowShadowCascades;
	float4 SnowPointPositionRadius[16];
	float4 SnowPointColorIntensity[16];
	float4 SnowCullBounds; // minimum/maximum world Y, culling enabled, unused
	float4 SnowFrustumPlanes[6];
};

struct SnowControlPoint {
	float2 uv : TEXCOORD0;
};

struct SnowPatchFactors {
	float edge[4] : SV_TessFactor;
	float inside[2] : SV_InsideTessFactor;
};

struct SnowPixelInput {
	float4 position : SV_POSITION;
	float3 worldPosition : TEXCOORD0;
	float3 surfaceNormal : NORMAL;
	float movementOffset : TEXCOORD1;
};

#endif

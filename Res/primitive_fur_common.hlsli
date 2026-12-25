#ifndef PRIMITIVE_FUR_COMMON_HLSLI
#define PRIMITIVE_FUR_COMMON_HLSLI

// Compact GS output: 28 scalars x 36 maximum vertices < 1024. The pixel
// wrapper reconstructs the ordinary forward-lighting input only after cutout.
struct FurPixelInput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float3 rootLocal : TEXCOORD1;
	float3 maskCoordinates : TEXCOORD2; // xy in metres; z = shell h or -(1 + fin h)
	nointerpolation float4 profile : TEXCOORD3; // density, coverage mode, front face, stain material flag
	nointerpolation float4 stain : TEXCOORD4;
	nointerpolation float4 color : COLOR0; // rgb tint; w = roughness
};

#endif

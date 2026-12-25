/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct FoliageVertex {
	float3 position : POSITION;
	float3 texcoordBlade : TEXCOORD0;
	float4 instancePositionScale : INST_POSITION_SCALE0;
	float4 instanceNormalYaw : INST_NORMAL_YAW0;
	float4 instanceColorWind : INST_COLOR_WIND0;
};

struct FoliageVertexOutput {
	float4 position : SV_POSITION;
	float3 texcoordBlade : TEXCOORD0;
	float3 positionWS : TEXCOORD1;
	float3 normalWS : TEXCOORD2;
	float3 tangentWS : TEXCOORD3;
	float3 bitangentWS : TEXCOORD4;
	float4 colorWind : COLOR0;
};

cbuffer FoliageFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
	float4 LightDirectionTime;
	float4 FoliageParams;
	float4 FoliageMaterialParams;
};

float3 SafeNormalize(float3 value, float3 fallback) {
	return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float4 FoliageBladeUvRect(float seed) {
	const int index = min(8, (int)floor(frac(seed) * 9.0f));
	if (index == 0) return float4(0.028f, 0.065f, 0.101f, 0.930f);
	if (index == 1) return float4(0.140f, 0.065f, 0.192f, 0.930f);
	if (index == 2) return float4(0.200f, 0.065f, 0.300f, 0.930f);
	if (index == 3) return float4(0.330f, 0.065f, 0.385f, 0.930f);
	if (index == 4) return float4(0.407f, 0.065f, 0.500f, 0.930f);
	if (index == 5) return float4(0.530f, 0.065f, 0.585f, 0.930f);
	if (index == 6) return float4(0.620f, 0.065f, 0.709f, 0.930f);
	if (index == 7) return float4(0.719f, 0.065f, 0.790f, 0.930f);
	return float4(0.807f, 0.065f, 0.965f, 0.930f);
}

float FoliageBladeWidthScale(float seed) {
	const float4 rect = FoliageBladeUvRect(seed);
	return lerp(0.62f, 1.62f, saturate(((rect.z - rect.x) - 0.04f) / 0.12f));
}

FoliageVertexOutput main(FoliageVertex input) {
	FoliageVertexOutput output;
	const float scale = input.instancePositionScale.w;
	const float yaw = input.instanceNormalYaw.w;
	const float sy = sin(yaw);
	const float cy = cos(yaw);
	const float bladeSeed = frac(input.instanceColorWind.w + input.texcoordBlade.z);
	const float topMask = saturate(input.position.y);
	const float2 windDir2 = normalize(float2(0.82f, 0.36f));
	const float windWave = dot(input.instancePositionScale.xz, windDir2) * 0.42f + LightDirectionTime.w * 0.62f;
	const float detailWave = dot(input.instancePositionScale.xz, float2(-windDir2.y, windDir2.x)) * 0.14f + LightDirectionTime.w * 0.21f;
	const float instancePhase = input.instanceColorWind.w * 0.42f;
	const float windField = sin(windWave + instancePhase) * 0.84f + sin(windWave * 1.47f + detailWave + instancePhase * 0.35f) * 0.16f;
	const float wind = windField * FoliageParams.y * topMask * topMask;
	float3 local = input.position;
	local.xz *= scale * FoliageBladeWidthScale(bladeSeed);
	local.y *= scale * 1.25f;
	const float3 terrainNormal = SafeNormalize(input.instanceNormalYaw.xyz, float3(0.0f, 1.0f, 0.0f));
	const float3 upVector = SafeNormalize(lerp(float3(0.0f, 1.0f, 0.0f), terrainNormal, 0.55f), float3(0.0f, 1.0f, 0.0f));
	const float3 yawRight = float3(cy, 0.0f, sy);
	const float3 tangentX = SafeNormalize(yawRight - upVector * dot(yawRight, upVector), float3(1.0f, 0.0f, 0.0f));
	const float3 tangentZ = SafeNormalize(cross(upVector, tangentX), float3(0.0f, 0.0f, 1.0f));
	const float3 windDirectionWS = SafeNormalize(float3(windDir2.x, 0.0f, windDir2.y) - upVector * dot(float3(windDir2.x, 0.0f, windDir2.y), upVector), tangentX);
	float3 positionWS = input.instancePositionScale.xyz + tangentX * local.x + upVector * local.y + tangentZ * local.z;
	const float gust = sin(windWave * 0.33f + LightDirectionTime.w * 0.12f) * FoliageParams.y * 0.08f * topMask;
	positionWS += windDirectionWS * (wind + gust);
	positionWS += terrainNormal * 0.01f;
	float4 viewPosition = mul(ViewMatrix, float4(positionWS, 1.0f));
	output.position = mul(ProjectionMatrix, viewPosition);
	output.texcoordBlade = float3(input.texcoordBlade.xy, bladeSeed);
	output.positionWS = positionWS;
	output.normalWS = SafeNormalize(lerp(upVector, terrainNormal, 0.35f), float3(0.0f, 1.0f, 0.0f));
	output.tangentWS = tangentX;
	output.bitangentWS = tangentZ;
	output.colorWind = input.instanceColorWind;
	return output;
}

#ifndef FORWARD_INDIRECT_OUTPUT_HLSLI
#define FORWARD_INDIRECT_OUTPUT_HLSLI
// RT0 is unchanged total linear HDR. RT1 is its actual AO-eligible diffuse
// indirect contribution, never a guessed fraction of RT0. Every foreground
// opaque writer replaces RT1 (including explicit zero for unlit).
struct ForwardLightingOutput {
	float4 color : SV_Target0;
	float4 indirect : SV_Target1;
};
ForwardLightingOutput MakeForwardLightingOutput(float4 color, float3 indirectDiffuse) {
	ForwardLightingOutput output;
	output.color = color;
	// Match source alpha on both RTs for the legacy foliage alpha path.
	output.indirect = float4(indirectDiffuse, color.a);
	return output;
}
// Opaque writes can use RT1.a to transport native surface attributes. The
// RGB payload is unchanged, and blend paths retain the ordinary alpha.
float2 SurfaceOctSign(float2 value) {
	return float2(value.x < 0.0f ? -1.0f : 1.0f, value.y < 0.0f ? -1.0f : 1.0f);
}

float EncodeOpaqueSurface(float3 geometryNormal, float roughness) {
	const float normL1 = dot(abs(geometryNormal), float3(1.0f, 1.0f, 1.0f));
	if (!(normL1 > 1e-6f && normL1 < 1e12f && roughness >= 0.0f && roughness <= 1.0f)) return 1.0f;
	const float3 oct = geometryNormal / normL1;
	const float2 folded = oct.z >= 0.0f ? oct.xy : (1.0f - abs(oct.yx)) * SurfaceOctSign(oct.xy);
	const uint2 xy = (uint2)round(saturate(folded * 0.5f + 0.5f) * 255.0f);
	const uint r = (uint)round(saturate(roughness) * 255.0f);
	const uint packed = xy.x | (xy.y << 8) | (r << 16);
	// R32 alpha preserves every integer in [-2^24, -1] exactly.
	return -(float)(packed + 1u);
}

bool DecodeOpaqueSurface(float packedAlpha, out float3 geometryNormal, out float roughness) {
	geometryNormal = 0.0f;
	roughness = 0.68f;
	if (!(packedAlpha <= -1.0f && packedAlpha >= -16777216.0f)) return false;
	const uint packed = (uint)(-packedAlpha) - 1u;
	const float2 oct = float2(packed & 255u, (packed >> 8) & 255u) * (2.0f / 255.0f) - 1.0f;
	float3 normal = float3(oct, 1.0f - abs(oct.x) - abs(oct.y));
	normal.xy += SurfaceOctSign(normal.xy) * min(normal.z, 0.0f);
	geometryNormal = normalize(normal);
	roughness = (float)(packed >> 16) * (1.0f / 255.0f);
	return true;
}

ForwardLightingOutput MakeOpaqueSurfaceOutput(float4 color, float3 indirectDiffuse,
	float3 geometryNormal, float roughness) {
	ForwardLightingOutput output;
	output.color = color;
	output.indirect = float4(indirectDiffuse, EncodeOpaqueSurface(geometryNormal, roughness));
	return output;
}

float ForwardCascadeDebugIndirectScale(float cascadeDebug, float shadowsEnabled) {
	// Existing cascade overlay is lerp(C, C*.45 + debug*.55, .55).
	return cascadeDebug >= 0.5f && shadowsEnabled >= 0.5f ? 0.6975f : 1.0f;
}
#endif

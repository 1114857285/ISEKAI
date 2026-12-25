#include "snow_tessellation_shared.hlsli"
#include "forward_indirect_output.hlsli"
#include "shadow_receiver_plane.hlsli"

Texture2DArray SnowShadowMap : register(t1);

float SunVisibility(float3 world, float3 worldDdx, float3 worldDdy) {
	if (SnowShadowParams.x < 0.5) return 1.0;
	uint count = (uint)clamp(SnowShadowCascades.x + 0.5, 1.0, 4.0);
	uint cascade = 0u;
	float viewDepth = mul(SnowView, float4(world, 1.0)).z;
	if (count > 1u && viewDepth > SnowShadowSplits.x) cascade = 1u;
	if (count > 2u && viewDepth > SnowShadowSplits.y) cascade = 2u;
	if (count > 3u && viewDepth > SnowShadowSplits.z) cascade = 3u;
	[loop] for (uint slice = cascade; slice < count; ++slice) {
		float4x4 lightMatrix = SnowShadowMatrices[slice];
		float4 clipPos = mul(lightMatrix, float4(world, 1.0));
		if (abs(clipPos.w) < 1e-6) continue;
		float3 ndc = clipPos.xyz / clipPos.w;
		float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
		if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) continue;
		float2 gradient = ShadowReceiverDepthGradient(clipPos,
			mul(lightMatrix, float4(worldDdx, 0.0)), mul(lightMatrix, float4(worldDdy, 0.0)));
		uint width, height, slices;
		SnowShadowMap.GetDimensions(width, height, slices);
		return ShadowReceiverBilinearPCF(SnowShadowMap, uv, slice, uint2(width, height),
			ndc.z - SnowShadowParams.y, gradient);
	}
	return 1.0;
}

float SnowHash(float2 coordinate) {
	float3 p = frac(float3(coordinate.x, coordinate.y, coordinate.x) * 0.1031);
	p += dot(p, p.yzx + 33.33);
	return frac((p.x + p.y) * p.z);
}

float SnowClump(float2 coordinate) {
	float2 cell = floor(coordinate);
	float2 blend = frac(coordinate);
	blend = blend * blend * (3.0 - 2.0 * blend);
	return lerp(lerp(SnowHash(cell), SnowHash(cell + float2(1.0, 0.0)), blend.x),
		lerp(SnowHash(cell + float2(0.0, 1.0)), SnowHash(cell + 1.0), blend.x), blend.y);
}

ForwardLightingOutput main(SnowPixelInput input) {
	float3 worldDdx = ddx(input.worldPosition);
	float3 worldDdy = ddy(input.worldPosition);
	float3 normal = normalize(input.surfaceNormal);
	float3 sun = normalize(SnowSun.xyz);
	float shadow = lerp(1.0, SunVisibility(input.worldPosition, worldDdx, worldDdy), saturate(SnowSun.w));
	// Both factors follow the signed, depth-writing geometry, not a projected
	// track texture. Packed troughs tighten/darken; displaced powder keeps a
	// brighter crest and varied clumps. Retain contrast in diffuse light.
	float compaction = smoothstep(0.006, 0.125, -input.movementOffset);
	float powder = smoothstep(0.009, 0.095, input.movementOffset);
	float slope = sqrt(saturate(1.0 - normal.y * normal.y));
	float2 xz = input.worldPosition.xz;
	float2 grainUv = xz * 23.0;
	float grainWidth = max(length(ddx(grainUv)), length(ddy(grainUv)));
	float grain = (SnowHash(floor(grainUv)) - 0.5) * (1.0 - saturate(grainWidth)) *
		lerp(0.065, 0.018, compaction);
	float clumps = (SnowClump(xz * 7.5) - 0.5) * lerp(0.054, 0.22, powder) * (1.0 - 0.55 * compaction);
	float3 albedo = lerp(float3(0.79, 0.87, 0.93), float3(0.42, 0.52, 0.67), compaction);
	albedo = lerp(albedo, float3(0.96, 0.98, 0.995), powder * (1.0 - slope * 0.34));
	albedo = saturate(albedo + grain + clumps);
	float cavity = lerp(1.0, 0.62, compaction);
	float sky = lerp(0.61, 1.0, saturate(normal.y));
	float3 indirect = albedo * float3(0.49, 0.57, 0.68) * (sky * cavity * SnowLighting.x);
	float sunDiffuse = saturate(dot(normal, sun));
	float3 direct = albedo * float3(0.91, 0.91, 0.88) * (sunDiffuse * shadow * 0.85 * SnowLighting.y);
	uint pointCount = (uint)clamp(SnowLighting.z, 0.0, 16.0);
	[loop] for (uint i = 0u; i < pointCount; ++i) {
		const float4 light = SnowPointPositionRadius[i];
		float3 offset = light.xyz - input.worldPosition;
		float squareMeters = dot(offset, offset);
		if (light.w <= 0.001 || squareMeters >= light.w * light.w) continue;
		float toLight = rsqrt(max(squareMeters, 0.0001));
		float falloff = 1.0 - squareMeters / (light.w * light.w);
		float response = saturate(dot(normal, offset * toLight)) * falloff * falloff / max(squareMeters, 0.7);
		direct += albedo * SnowPointColorIntensity[i].rgb *
			(SnowPointColorIntensity[i].a * response * SnowLighting.w * 0.32);
	}
	return MakeForwardLightingOutput(float4(indirect + direct, 1.0), indirect);
}

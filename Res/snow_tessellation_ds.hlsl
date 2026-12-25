#include "snow_tessellation_shared.hlsli"

// x: absolute offset used by collision and rendering; y: change from rest.
StructuredBuffer<float2> SnowOffsetsMeters : register(t0);

float2 OffsetAt(uint2 texel) {
	return SnowOffsetsMeters[texel.y * SnowGridAndPatchCounts.x + texel.x];
}

[domain("quad")]
SnowPixelInput main(SnowPatchFactors factors, float2 domainUv : SV_DomainLocation,
	const OutputPatch<SnowControlPoint, 4> control) {
	float2 uv = lerp(lerp(control[0].uv, control[1].uv, domainUv.x),
		lerp(control[2].uv, control[3].uv, domainUv.x), domainUv.y);
	uint2 dimensions = SnowGridAndPatchCounts.xy;
	float2 gridPoint = saturate(uv) * float2(dimensions - 1u);
	uint2 p = min(uint2(gridPoint), dimensions - 2u);
	float2 s = gridPoint - float2(p);
	float2 a = OffsetAt(p);
	float2 b = OffsetAt(p + uint2(1, 0));
	float2 c = OffsetAt(p + uint2(0, 1));
	float2 d = OffsetAt(p + uint2(1, 1));
	// Use the same a-to-d diagonal as Jolt HeightFieldShape::ProjectOntoSurface.
	// The sampled vertex heights match the source collision surface; raster
	// interpolation between tessellated vertices is still an approximation.
	float2 dX = s.y >= s.x ? d - c : b - a;
	float2 dZ = s.y >= s.x ? c - a : d - b;
	float2 offsets = a + dX * s.x + dZ * s.y;
	float2 gradient = float2(dX.x, dZ.x) * SnowSurface.yz;
	float2 worldXZ = SnowBounds.xy + uv * SnowBounds.zw;
	SnowPixelInput output;
	output.worldPosition = float3(worldXZ.x, SnowSurface.x + offsets.x, worldXZ.y);
	output.position = mul(SnowProjection, mul(SnowView, float4(output.worldPosition, 1.0)));
	output.surfaceNormal = normalize(float3(-gradient.x, 1.0, -gradient.y));
	output.movementOffset = offsets.y;
	return output;
}

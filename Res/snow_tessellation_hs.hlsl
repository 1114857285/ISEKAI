#include "snow_tessellation_shared.hlsli"

float EdgeFactor(float2 cornerA, float2 cornerB) {
	float2 midpoint = SnowBounds.xy + (cornerA + cornerB) * 0.5 * SnowBounds.zw;
	float horizontalMeters = length(midpoint - SnowCamera.xz);
	// Equal endpoints produce equal factors on both sides of a patch seam.
	return lerp(24.0, 3.0, smoothstep(6.0, 26.0, horizontalMeters));
}

bool PatchOutsideView(float2 minUv, float2 maxUv) {
	if (SnowCullBounds.z < 0.5) return false;
	float2 minXZ = SnowBounds.xy + minUv * SnowBounds.zw;
	float2 maxXZ = SnowBounds.xy + maxUv * SnowBounds.zw;
	float3 minimum = float3(minXZ.x, SnowCullBounds.x, minXZ.y);
	float3 maximum = float3(maxXZ.x, SnowCullBounds.y, maxXZ.y);
	float3 center = (minimum + maximum) * 0.5;
	// Bounds use the extrema of the same immutable height grid as the DS.
	// Add a world-space guard band for precision and patches at view edges.
	float3 halfExtent = (maximum - minimum) * 0.5 + 0.03;
	bool rejected = false;
	[unroll] for (uint i = 0u; i < 6u; ++i) {
		float4 plane = SnowFrustumPlanes[i];
		float furthestInside = dot(plane, float4(center, 1.0)) + dot(abs(plane.xyz), halfExtent);
		rejected = rejected || furthestInside < -0.001;
	}
	return rejected;
}

SnowPatchFactors PatchFactors(InputPatch<SnowControlPoint, 4> control) {
	SnowPatchFactors factors;
	if (PatchOutsideView(control[0].uv, control[3].uv)) {
		// A zero edge factor culls the whole patch before domain invocations.
		// This never changes the edge LOD of a still-visible neighbour.
		return (SnowPatchFactors)0;
	}
	// Direct3D quad order: u=0, v=0, u=1, v=1.
	factors.edge[0] = EdgeFactor(control[0].uv, control[2].uv);
	factors.edge[1] = EdgeFactor(control[0].uv, control[1].uv);
	factors.edge[2] = EdgeFactor(control[1].uv, control[3].uv);
	factors.edge[3] = EdgeFactor(control[2].uv, control[3].uv);
	factors.inside[0] = max(factors.edge[1], factors.edge[3]);
	factors.inside[1] = max(factors.edge[0], factors.edge[2]);
	return factors;
}

[domain("quad")]
[partitioning("fractional_even")]
[outputtopology("triangle_cw")]
[outputcontrolpoints(4)]
[patchconstantfunc("PatchFactors")]
[maxtessfactor(24.0)]
SnowControlPoint main(InputPatch<SnowControlPoint, 4> control, uint controlId : SV_OutputControlPointID) {
	return control[controlId];
}

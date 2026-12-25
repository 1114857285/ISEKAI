#include "snow_tessellation_shared.hlsli"

SnowControlPoint main(uint vertex : SV_VertexID) {
	uint patchIndex = vertex / 4u;
	uint corner = vertex & 3u;
	uint2 count = SnowGridAndPatchCounts.zw;
	uint2 base = uint2(patchIndex % count.x, patchIndex / count.x);
	uint2 edgePoint = base + uint2(corner & 1u, corner >> 1u);
	SnowControlPoint output;
	output.uv = float2(edgePoint) / float2(count);
	return output;
}

#ifndef POINT_LIGHT_CLUSTERS
#define POINT_LIGHT_CLUSTERS
#include "point_light_cluster_config.hlsli"

StructuredBuffer<uint> PointLightClusterMasks : register(t33);

uint PointLightCandidateMask(float4 screenPosition, uint lightCount, bool enabled) {
    const uint allLights = (1u << lightCount) - 1u;
    uint mask = allLights;
    [branch] if (enabled) {
        // D3D raster interpolation returns rcp(interpolated 1/w). For this projection clip W is view Z.
        const float viewDepth = screenPosition.w;
        const int exponent = int((asuint(viewDepth) >> 23) & 255u);
        const uint slice = (uint)clamp(exponent - POINT_LIGHT_FIRST_EXPONENT, 0, POINT_LIGHT_DEPTH_SLICES - 1);
        const uint2 tile = uint2(screenPosition.xy) / POINT_LIGHT_TILE_SIZE;
        const uint width = PointLightClusterMasks[0];
        const uint height = PointLightClusterMasks[1];
        [branch] if (tile.x < width && tile.y < height) {
            const uint cluster = (slice * height + tile.y) * width + tile.x;
            mask = PointLightClusterMasks[POINT_LIGHT_CLUSTER_HEADER + cluster] & allLights;
        }
    }
    return mask;
}
#endif

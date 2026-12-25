#include "point_light_cluster_config.hlsli"

cbuffer ClusterInput : register(b0) {
    uint4 Grid; // tile columns, tile rows, published light count, padding
    int4 ScreenTileBounds[POINT_LIGHT_CLUSTER_MAX]; // inclusive left, top, right, bottom
    int4 DepthSliceBounds[POINT_LIGHT_CLUSTER_MAX];  // inclusive first and last depth slice
};
RWStructuredBuffer<uint> Masks : register(u0);

[numthreads(8, 4, 2)]
void main(uint3 cell : SV_DispatchThreadID) {
    if (cell.x >= Grid.x || cell.y >= Grid.y || cell.z >= POINT_LIGHT_DEPTH_SLICES) return;
    uint mask = 0u;
    const int3 cluster = int3(cell);
    [loop] for (uint light = 0; light < Grid.z; ++light) {
        const int4 rectangle = ScreenTileBounds[light];
        const int2 depth = DepthSliceBounds[light].xy;
        if (all(cluster.xy >= rectangle.xy) && all(cluster.xy <= rectangle.zw) &&
            cluster.z >= depth.x && cluster.z <= depth.y)
            mask |= 1u << light;
    }
    const uint index = (cell.z * Grid.y + cell.y) * Grid.x + cell.x;
    Masks[POINT_LIGHT_CLUSTER_HEADER + index] = mask;
    if (index == 0) {
        Masks[0] = Grid.x;
        Masks[1] = Grid.y;
    }
}

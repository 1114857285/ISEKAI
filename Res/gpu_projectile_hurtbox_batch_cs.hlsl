// One group per projectile's frozen X/Z cell rectangle. This finds CPU grid
// membership, not a physical hit. CPU restores its first shared cell order.
struct CellRect
{
    int minX;
    int minZ;
    int maxX;
    int maxZ;
};

cbuffer Batch : register(b0)
{
    uint targetCount;
    uint candidateCapacity;
};

StructuredBuffer<CellRect> rects : register(t0); // targets, then queries
RWStructuredBuffer<uint> rows : register(u0);  // count, then target indices
groupshared uint matches;

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    if (lane == 0) matches = 0;
    GroupMemoryBarrierWithGroupSync();

    const CellRect query = rects[targetCount + group.x];
    const uint row = group.x * (candidateCapacity + 1);
    for (uint i = lane; i < targetCount; i += 64)
    {
        const CellRect target = rects[i];
        if (target.minX <= query.maxX && query.minX <= target.maxX &&
            target.minZ <= query.maxZ && query.minZ <= target.maxZ)
        {
            uint index;
            InterlockedAdd(matches, 1, index);
            if (index < candidateCapacity) rows[row + 1 + index] = i;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    // An overflowed row is not a partial answer. Publish the full count so
    // the CPU can fall back instead of dropping candidates.
    if (lane == 0) rows[row] = matches;
}

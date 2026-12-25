#include "legion_device_combat_common.hlsli"

// Hash 4 m XZ cells after the final body solve. The caller verifies each
// candidate's actual cell, so collisions can add work but never duplicate hits.
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i=tid.x;
    if (i>=actorCount) return;
    work[ContactHead(i)]=NoUnit;
    if (units[i].hp<=0.f) return;
    uint old;
    InterlockedExchange(work[Head(Cell(units[i].root.xz))],i,old);
    work[26u*actorCount+i]=old;
}

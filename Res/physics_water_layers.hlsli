// Lowest open space and exposed upper surface of a projected solid.
// Pressure can travel under an obstruction without climbing through it.
bool hasUpper(uint i) { return state.Load(4*(UPPER_FLOOR*cells()+i)) != 0; }
float upperY(uint i) {
    uint y=state.Load(4*(UPPER_FLOOR*cells()+i));
    return y?unkey(y):waterDryLevel;
}
bool floorSolid(uint i) {return state.Load(4*(BLOCK_LO*cells()+i))==0;}
float obstacleHeight(uint i){return f16tof32(state.Load(4*(UPPER_MASK*cells()+i))>>16u);}
uint footMask(uint i){return state.Load(4*(CONTACT_MASK*cells()+i))&65535u;}
uint2 quarterCell(float2 xz,uint2 xy){
    return uint2(clamp(floor(4.*((xz-float2(originX,originZ))/pitch-float2(xy)+.5)),0,3));
}
bool touchesPost(uint i,uint2 xy,float3 pos){
    uint mask=footMask(i);
    uint2 cell=quarterCell(pos.xz,xy);
    return (mask&(1u<<(cell.x+4u*cell.y)))!=0&&pos.y<=ground[i]+obstacleHeight(i);
}
uint passage(uint i){return state.Load(4*(CONTACT_MASK*cells()+i))>>16u;}
bool sideWall(uint i,uint j,bool alongX){
    return CrossesSide(passage(i)|passage(j),alongX);
}
float underCeiling(uint i) {
    uint raw=state.Load(4*(BLOCK_LO*cells()+i));
    return raw==0xffffffffu||!raw?1.e6:unkey(raw);
}
float lowerLevel(uint i,float h) {return floorSolid(i)?ground[i]:min(bed(i)+h,underCeiling(i)-.06);}
bool openSource(uint i) {
    return !floorSolid(i)&&!hasUpper(i);
}
// One deterministic group per pour. Use the actual discrete open area:
// neither hidden water inside masonry nor lost volume at covered points.
groupshared float openWeight[128];
[numthreads(128,1,1)]
void OpenArea(uint3 g:SV_GroupID,uint lane:SV_GroupIndex) {
    Pour s=pourList[g.x];
    float2 lower=float2(originX,originZ);
    int2 first=max(0,int2(floor((s.centre-s.radius-lower)/pitch)));
    int2 last=min(int2(nx,nz),int2(ceil((s.centre+s.radius-lower)/pitch))+1);
    uint2 n=uint2(max(0,last-first));
    float sum=0;
    for(uint j=lane;j<n.x*n.y;j+=128){
        uint2 p=uint2(first)+uint2(j%n.x,j/n.x);
        float2 q=(lower+float2(p)*pitch-s.centre)/s.radius;
        float w=max(0,1-dot(q,q));
        if(w>0&&openSource(at(p.x,p.y)))sum+=w;
    }
    openWeight[lane]=sum;
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint stride=64;stride>0;stride>>=1){
        if(lane<stride)openWeight[lane]+=openWeight[lane+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if(!lane){
        float target=1.57079632679*s.radius*s.radius;
        S(WATER_FIELDS,g.x,target/max(.001,openWeight[0]*pitch*pitch));
    }
}
float sillAt(uint i,uint face){
    uint raw=state.Load(4u*(SILLS*cells()+i));
    return f16tof32((face==OVER_X?raw:raw>>16u)&65535u);
}
// Snapshot the cover before the ballistic pass. Its ordinary slot can
// temporarily hold the upper-layer vertical energy. Depth samples this
// immutable snapshot only for actual post-limit incoming fluxes.
float2 previousFoam(uint i){
    return unpackValues(state.Load(4*(ADVECTED*cells()+i)));
}
#include "../Physics/PhysicsWaterSurface.h"

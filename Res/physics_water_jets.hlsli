// AI_NAV_PHYSICS_WATER. A sparse 3-D broad phase only for water which
// has left a supporting surface. A hash match is never a contact test.
Fall readFall(uint offset){
    uint4 a=state.Load4(offset),c=state.Load4(offset+32);
    float4 b=asfloat(state.Load4(offset+16)),d=asfloat(state.Load4(offset+48));
    Fall p;
    p.p=asfloat(a.xyz);p.units=a.w;p.v=b.xyz;p.age=b.w;
    p.concentration=asfloat(c.x);p.initialY=asfloat(c.y);p.period=asfloat(c.z);p.edge=c.w;
    float2 shape=unpackValues(asuint(d.x));
    p.span=shape.x;p.agitation=shape.y;p.head=d.z;p.dye=d.y;p.birth=asuint(d.w);
    return p;
}
void writeFall(uint i,Fall p,bool newSlot){
    state.Store4(i,uint4(asuint(p.p),p.units));
    state.Store4(i+16,asuint(float4(p.v,p.age)));
    state.Store3(i+32,asuint(float3(p.concentration,p.initialY,p.period)));
    if(newSlot)state.Store(i+44,p.edge);
    state.Store4(i+48,uint4(packValues(float2(p.span,p.agitation)),asuint(p.dye),asuint(p.head),p.birth));
}
uint cohort(uint edge){return cohortBase(cells())+4u*(randomBits(edge)&(cohortCount-1u));}
// Shift the bin lattice to avoid repeatedly missing a pair on opposite
// sides of a bin boundary. All threads use the same offset per step.
int3 airBin(float3 p){
    uint seed=randomBits(unused0);
    float3 offset=float3(seed&255u,(seed>>8u)&255u,(seed>>16u)&255u)*(1./256.);
    return int3(floor((p-float3(originX,0,originZ))*(1.62/pitch)+offset));
}
uint binAddress(int3 key){
    uint3 u=asuint(key);
    uint h=(u.x*92837111u)^(u.y*689287499u)^(u.z*283923481u);
    return binBase(cells())+4u*(h&(binCount-1u));
}
[numthreads(64,1,1)]
void BinFalls(uint3 id:SV_DispatchThreadID){
    uint src=fallBase(cells(),hIn);
    if(id.x>=min(state.Load(src+4),fallsMax))return;
    float3 p=asfloat(state.Load3(src+fallHeaderBytes+id.x*fallBytes));
    uint next;
    state.InterlockedExchange(binAddress(airBin(p)),id.x+1u,next);
    state.Store(linkBase(cells())+4u*id.x,next);
#if defined(CROWN_FLIP)
    state.InterlockedAdd(crowdAt(cells(),(binAddress(airBin(p))-binBase(cells()))>>2u),1u,next);
#endif
}
float contactRadius(float volume,float len){
    return min(.29*pitch,.09+sqrt(volume/(3.14159265*max(.12,len))));
}
void mixFalls(uint id,uint src,inout Fall p){
    int3 key=airBin(p.p);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_CROWDED. A bin of more than 32 is left as it is, both sides of
    // each pair (below). That was only known after 32 steps along its list, each
    // to an address that is nowhere near the last: with a quarter of the city
    // under water nearly all of the time went into lists that were then dropped.
    // One that is alone in its bin has nobody to meet.
    uint crowd=state.Load(crowdAt(cells(),(binAddress(key)-binBase(cells()))>>2u));
    [branch]if(crowd<2u||crowd>32u)return;
#endif
    uint next=state.Load(binAddress(key));
    float3 dv=0;
    float mass=0,disturbance=0;
    float radius=contactRadius(float(p.units)*fallUnit,p.period*length(p.v));
    // Common bucket mass gives a symmetric pair exchange and bounds
    // every contribution. Use the old ping for *all* neighbour reads.
    [loop]for(uint iter=0;iter<32u&&next;iter++){
        uint j=next-1u;
        next=state.Load(linkBase(cells())+4u*j);
        uint off=src+fallHeaderBytes+j*fallBytes;
        uint4 a=state.Load4(off);
        float3 other=asfloat(a.xyz);
        if(any(airBin(other)!=key))continue;
        mass+=float(a.w);
        if(j==id)continue;
        uint2 clockEdge=state.Load2(off+40);
        if(clockEdge.y==p.edge)continue;
        float3 dx=p.p-other,v=asfloat(state.Load3(off+16)),rel=p.v-v;
        float r2=dot(dx,dx),rv=dot(dx,rel),speed2=dot(rel,rel);
        if(rv>=0||speed2<=.36)continue;
        float reach=radius+contactRadius(float(a.w)*fallUnit,asfloat(clockEdge.x)*length(v));
        if(r2>=reach*reach)continue;
        float k=ContactWeight(r2,rv,speed2,reach,dt);
        float3 along=p.v+v;
        along=dot(along,along)>.01?normalize(along):float3(0,-1,0);
        // Part of the relative motion fans out across the common
        // stream. The remainder is dissipated and aerates the surface.
        float weight=k*float(a.w);
        float3 fan=cross(along,rel);
        dv+=weight*float3(PairDelta(rel.x,fan.x),PairDelta(rel.y,fan.y),PairDelta(rel.z,fan.z));
        disturbance+=weight*min(1.,speed2*.016);
    }
    // Oversubscribed bins skip the *entire* pair update on both sides.
    if(next==0&&disturbance>0){
        p.v+=dv/max(1.,mass);
        p.agitation=saturate(p.agitation+2.45*disturbance/max(1.,mass));
        uint old;
        state.InterlockedAdd(statsBase(cells()),1,old);
    }
}

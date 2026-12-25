// AI_NAV_PHYSICS_WATER. GPU twin of Physics/PhysicsWater.h: the same three
// passes (Faces, Limit, Depth) on the same finite-volume grid, one thread per
// cell over the active rectangle. Every field lives in one byte buffer at
// field * cells * 4; the ping-pong fields are chosen by the constants.
// The grid is the terrain lattice itself (Fracture ground buffer, world Y).
#include "../Physics/PhysicsWaterBed.h"
cbuffer Water : register(b0) {
    uint nx, nz, x0, z0;          // grid size; active rectangle origin
    uint wx, wz, flags, pours;    // bit 0 edge sink, bits 16..31 sample period
    float pitch, dt, gravity, manning2;
    float dry, drain, originX, originZ;
    uint hIn, hOut, uIn, uOut;    // field indices
    uint wIn, wOut, summaryStride, unused0;   // unused0: fracture cells (Footprint)
#ifdef CROWN_WATER_LAYERS
    float4 tracer; // pulse centre xz, radius and elapsed observation time
    float4 region;
    float4 gauges[3];
    uint openingCount,openingMask;
#endif
};
struct Pour { float2 centre; float radius, rate; };   // rate: m/s of depth at the centre
StructuredBuffer<float> ground : register(t0);
StructuredBuffer<Pour> pourList : register(t1);
RWByteAddressBuffer state : register(u0);
#ifdef CROWN_WATER_LAYERS
#include "physics_water_fields.hlsli"
#include "physics_water_air.hlsli"
#include "../Physics/PhysicsWaterColumn.h"
StructuredBuffer<float> reference : register(t5); // initial elevation, then paving
struct Report {float4 flow;float4 detail;float4 peak;uint mask,slot;float2 upper;};
RWStructuredBuffer<Report> summary : register(u1);
#else
RWStructuredBuffer<float4> summary : register(u1);
#endif

static const uint QX = 6, QZ = 7, KF = 8, BLOCK_LO = 9, BLOCK_HI = 10;
uint cells() { return nx * nz; }
uint at(uint x, uint z) { return x + nx * z; }
float F(uint field, uint i) { return asfloat(state.Load(4 * (field * cells() + i))); }
void S(uint field, uint i, float v) { state.Store(4 * (field * cells() + i), asuint(v)); }
// Sortable float keys (as crown_ground.hlsl) for the structure footprints.
float unkey(uint u) { return asfloat(u ^ ((u & 0x80000000u) != 0u ? 0x80000000u : 0xffffffffu)); }

// The bed the water sees: the ground, or the roof of a standing structure
// whose lowest solid reaches down to the ground (gates and arches pass).
float bed(uint i) {
    const float g = ground[i];
#ifdef CROWN_WATER_LAYERS
    return g;
#else
    const uint lo = state.Load(4 * (BLOCK_LO * cells() + i));
    const float bottom = lo == 0xffffffffu ? 3.4e38f : unkey(lo);
    const float top = unkey(state.Load(4 * (BLOCK_HI * cells() + i)));
    return bottom < g + 1.5f ? max(g, top) : g;
#endif
}
#ifdef CROWN_WATER_LAYERS
uint sampleCellID(uint i,uint x){return SampleCell(i,x,flags>>16u);}
#include "physics_water_layers.hlsli"
#endif
#ifdef CROWN_WATER_LAYERS
bool cell(uint2 id, out uint x, out uint z) {
    x = x0 + id.x; z = z0 + id.y;
    return id.x < wx && id.y < wz && x < nx && z < nz;
}
#include "../Physics/PhysicsWaterImpact.h"
#include "../Physics/PhysicsWaterOpening.h"
#include "physics_water_ripples.hlsli"
#include "physics_water_lab.hlsli"
#include "physics_water_fv.hlsli"
#include "physics_falls.hlsli"
#include "physics_spray.hlsli"
#include "physics_water_surface.hlsli"
#include "physics_water_depth.hlsli"
#if defined(CROWN_FLIP)
#include "physics_water_soak.hlsli"
#endif
#else
// Compatibility with builds predating the two-layer state buffer.
float flowDepth(float ba, float ha, float bb, float hb, float v) {
    return max(0.f, (v >= 0 ? ba + ha : bb + hb) - max(ba, bb));
}
float accelerate(float v, float ba, float ha, float bb, float hb) {
    const float ea = ba + ha, eb = bb + hb;
    const float wet = max(ea, eb) - max(ba, bb);
    v -= gravity * dt * (eb - ea) / pitch;
    v /= 1.f + gravity * manning2 * abs(v) * dt / pow(max(max(wet, dry),1.e-6), 4.f / 3.f);
    return wet <= dry ? 0.f : clamp(v, -0.5f * pitch / dt, 0.5f * pitch / dt);
}
// Momentum-conservative advection (Stelling & Duinmeijer 2003) of the face
// between cell i and j = i + step; `side` is the other axis' stride.
float advect(uint vIn, uint q, uint cross, uint i, uint step, uint side,
             bool first, bool lastJ, bool firstSide, bool lastSide) {
    const uint j = i + step;
    const float hbar = 0.5f * (F(hIn, i) + F(hIn, j));
    const float v = F(vIn, i);
    const float qi = 0.5f * ((first ? 0.f : F(q, i - step)) + F(q, i));
    const float qj = 0.5f * (F(q, i) + (lastJ ? 0.f : F(q, j)));
    const float ui = qi > 0 ? (first ? 0.f : F(vIn, i - step)) : v;
    const float uj = qj > 0 ? v : (lastJ ? 0.f : F(vIn, j));
    float a = (qj * uj - qi * ui - v * (qj - qi)) / (pitch * max(hbar, dry));
    const float cw = 0.25f * (F(cross, i) + F(cross, j) + (firstSide ? 0.f : F(cross, i - side) + F(cross, j - side)));
    if (cw > 0) a += cw * (v - (firstSide ? 0.f : F(vIn, i - side))) / pitch;
    else a += cw * ((lastSide ? 0.f : F(vIn, i + side)) - v) / pitch;
    // Velocity smoothing (PhysicsWater.h Settings::smoothing), weaker in the
    // last half metre; edges mirror the missing neighbour.
    const float lap = (lastJ ? v : F(vIn, j)) + (first ? v : F(vIn, i - step)) +
                      (lastSide ? v : F(vIn, i + side)) + (firstSide ? v : F(vIn, i - side)) - 4.f * v;
    return hbar <= 0.05f ? v : v - dt * a + 0.1f * saturate(hbar / 0.5f) * lap;
}
bool cell(uint2 id, out uint x, out uint z) {
    x = x0 + id.x; z = z0 + id.y;
    return id.x < wx && id.y < wz && x < nx && z < nz;
}

[numthreads(8, 8, 1)]
void Faces(uint3 id : SV_DispatchThreadID) {
    uint x, z;
    if (!cell(id.xy, x, z)) return;
    const uint i = at(x, z);
    const float b = bed(i), h = F(hIn, i);
    float u = 0, w = 0;
    if (x + 1 < nx) u = accelerate(advect(uIn, QX, wIn, i, 1, nx, x == 0, x + 2 >= nx, z == 0, z + 1 >= nz),
                                   b, h, bed(i + 1), F(hIn, i + 1));
    if (z + 1 < nz) w = accelerate(advect(wIn, QZ, uIn, i, nx, 1, z == 0, z + 2 >= nz, x == 0, x + 1 >= nx),
                                   b, h, bed(i + nx), F(hIn, i + nx));
    S(uOut, i, u);
    S(wOut, i, w);
}

[numthreads(8, 8, 1)]
void Limit(uint3 id : SV_DispatchThreadID) {
    uint x, z;
    if (!cell(id.xy, x, z)) return;
    const uint i = at(x, z);
    const float b = bed(i), h = F(hIn, i);
    float sum = 0;
    if (x + 1 < nx) { const float v = F(uOut, i); if (v > 0) sum += flowDepth(b, h, bed(i + 1), F(hIn, i + 1), v) * v; }
    if (z + 1 < nz) { const float v = F(wOut, i); if (v > 0) sum += flowDepth(b, h, bed(i + nx), F(hIn, i + nx), v) * v; }
    if (x) { const float v = F(uOut, i - 1); if (v < 0) sum -= flowDepth(bed(i - 1), F(hIn, i - 1), b, h, v) * v; }
    if (z) { const float v = F(wOut, i - nx); if (v < 0) sum -= flowDepth(bed(i - nx), F(hIn, i - nx), b, h, v) * v; }
    const float have = h * pitch, spend = dt * sum;
    S(KF, i, spend > have ? have / spend : 1.f);
}

float flux(uint i, uint j, float v) {
    const float h = flowDepth(bed(i), F(hIn, i), bed(j), F(hIn, j), v);
    return h * v * (v >= 0 ? F(KF, i) : F(KF, j));
}
[numthreads(8, 8, 1)]
void Depth(uint3 id : SV_DispatchThreadID) {
    uint x, z;
    if (!cell(id.xy, x, z)) return;
    const uint i = at(x, z);
    const float qx = x + 1 < nx ? flux(i, i + 1, F(uOut, i)) : 0.f;
    const float qz = z + 1 < nz ? flux(i, i + nx, F(wOut, i)) : 0.f;
    float net = -qx - qz;
    const float qwest=x?flux(i - 1, i, F(uOut, i - 1)):0;
    const float qsouth=z?flux(i - nx, i, F(wOut, i - nx)):0;
    net+=qwest+qsouth;
    // Gutters, cellars and soakage: a constant rate, and 1% of the depth
    // per second, so a flood recedes in a couple of minutes.
    float h = max(0.f, F(hIn, i) + dt / pitch * net - WaterDrainage(F(hIn,i),drain,dt));
    // Summoned water arrives as a smooth mound (rate at the centre).
    const float2 p = float2(originX + pitch * x, originZ + pitch * z);
    // Only on open ground: water summoned onto a roof or a trunk would
    // stand there as a column of the structure's height.
    if (bed(i) <= ground[i] + 0.01f)
    for (uint k = 0; k < pours; ++k) {
        const Pour s = pourList[k];
        const float r = length(p - s.centre) / s.radius;
        if (r < 1) h += dt * s.rate * (1 - r * r);
    }
    if ((flags & 1u) && (x == 0 || z == 0 || x + 1 == nx || z + 1 == nz)) h = 0;
    S(hOut, i, h);
    S(QX, i, qx);
    S(QZ, i, qz);
}

#endif

// One thread per 4x4 block of the whole grid, for the CPU (drag, flood
// loads, the active rectangle) and the HUD, as Phys::GpuWater::Block: mean
// depth of all 16 cells, mean velocity of the wet cells, max depth.
[numthreads(8, 8, 1)]
void Summary(uint3 id : SV_DispatchThreadID) {
#ifdef CROWN_WATER_LAYERS
    const uint rows=(z0+wz+3)/4-z0/4;
    if(tracing()&&id.y==0&&id.x<6)readGauge(id.x);
    [branch]if(recording()&&all(id.xy<sampleSide)){
        saveGrid(id.xy);
        uint pool=fallBase(cells(),hIn),count=min(fallsMax,state.Load(pool+4));
        for(uint slot=id.x+id.y*sampleSide;slot<count;slot+=sampleSide*sampleSide){
            uint base=pool+fallHeaderBytes+slot*fallBytes;
            if(asfloat(state.Load(base+52))<.001)continue; // display floor only
            uint pos;
            lab.InterlockedAdd(68,1,pos);
            if(pos<trackSlots)traceSample(airOffset+48u*pos,readFall(base),tracer.w);
        }
    }
    if((flags&2u)&&id.x<8u&&id.y<32u){
        uint x=min(nx-1,uOut+id.x),z=min(nz-1,wOut+id.y);
        uint i=at(x,z);
        Report q=(Report)0;
        q.flow=float4(originX+x*pitch,originZ+z*pitch,ground[i],floorSolid(i)?-500:min(999,underCeiling(i)));
        q.detail=float4(upperY(i),F(hIn,i),F(LEVEL,i),F(OVER+hIn,i));
        q.peak=float4(F(OVER_X,i),F(OVER_Z,i),F(uIn,i),F(wIn,i));
        q.mask=state.Load(4*(SHEET_LINKS*cells()+i));q.slot=state.Load(4*(UPPER_MASK*cells()+i))&65535u;
        q.upper.x=float(state.Load(4*(CONTACT_MASK*cells()+i))&65535u);
        summary[summaryStride*rows+2+id.x+8*id.y]=q;
    }
    if(id.x>=summaryStride||id.y>=rows)return;
    const uint bx=x0/4+id.x,bz=z0/4+id.y,sx=(nx+3)/4,sz=(nz+3)/4;
#else
    const uint bx = id.x, bz = id.y, sx = (nx + 3) / 4, sz = (nz + 3) / 4;
#endif
    if (bx >= sx || bz >= sz) return;
    float maxH = 0, sh = 0, su = 0, sw = 0, n = 0;
#ifdef CROWN_WATER_LAYERS
    float wetCount=0,over=0,silt=0,eta=0;
    float2 roofSum=0,roofVelocity=0;
    float upperCount=0;
    // The old max-load point cannot say what water actually touched a
    // wall. One extra block keeps the 16 lower samples in the same copy.
    uint panel[16];
    [unroll]for(uint tap=0;tap<16;tap++)panel[tap]=0;
    uint mask=0,tail=0;
#endif
    for (uint j = 0; j < 16; ++j) {
        const uint x = bx * 4 + (j & 3), z = bz * 4 + (j >> 2);
        if (x >= nx || z >= nz) continue;
        const uint i = at(x, z);
        const float h = F(hIn, i);
#ifdef CROWN_WATER_LAYERS
        const float topWater=F(OVER+hIn,i);
        const float visible=max(0,F(LEVEL,i)-bed(i));
        const float d=max(visible,topWater);
        maxH=max(maxH,d);
        sh+=h+topWater;
        over+=topWater;silt+=F(SILT+hIn,i)+F(SILT_OVER+hIn,i);
        wetCount+=d>.05;
        if(d<=.002)tail|=state.Load(4*(SHORE_HISTORY*cells()+i))>>20u;
        if(topWater>.01){
            mask|=1u<<(16+j);
            roofSum+=float2(upperY(i)+topWater,topWater);upperCount+=1;
            roofVelocity+=velocityAt(i,true);
        }
        if(visible<=.01)continue;
        mask|=1u<<j;
        float2 v=velocityAt(i,false);
        uint2 q=uint2(clamp(round(v*4)+256.,0.,511.));
        panel[j]=(uint)min(16383.,round(64*visible))|(q.x<<14u)|(q.y<<23u);
        eta+=F(LEVEL,i);su+=v.x;sw+=v.y;
#else
        maxH = max(maxH, h);
        sh += h;
        if (h <= 0.01f) continue;
        su += 0.5f * (F(uIn, i) + (x ? F(uIn, i - 1) : 0.f));
        sw += 0.5f * (F(wIn, i) + (z ? F(wIn, i - nx) : 0.f));
#endif
        n += 1;
    }
    float4 totals=float4(sh / 16.f, n > 0 ? su / n : 0.f, n > 0 ? sw / n : 0.f, maxH);
#ifdef CROWN_WATER_LAYERS
    Report report;
    report.flow=totals;
    report.detail=float4(wetCount,over,silt,n>0?eta/n:waterDryLevel);
    uint2 v=uint2(clamp(round(roofVelocity*(64./max(1,upperCount)))+8192.,0.,16383.));
    // Independent of area, mass and hydraulic contact. A dry block
    // retires as soon as its last visible skin has faded.
    report.peak=float4(0,0,0,tail?1.:0.);report.slot=(v.x<<4u)|(v.y<<18u);
    report.mask=mask;report.upper=roofSum/max(1,upperCount);
    const uint k=id.x+summaryStride*id.y;
    summary[k]=report;
    Report strip;
    strip.flow=asfloat(uint4(panel[0],panel[1],panel[2],panel[3]));
    strip.detail=asfloat(uint4(panel[4],panel[5],panel[6],panel[7]));
    strip.peak=asfloat(uint4(panel[8],panel[9],panel[10],panel[11]));
    strip.mask=panel[12];strip.slot=panel[13];strip.upper=asfloat(uint2(panel[14],panel[15]));
    summary[summaryStride*rows+((flags&2u)?258u:2u)+k]=strip;
    if(id.x+id.y==0){
        uint pool=dropBase(cells(),hIn);
        Report totalsHeader=(Report)0;
        // Reuse unused start offsets only in the CPU copy. Leave the draw
        // arguments in the particle pools untouched.
        totalsHeader.flow=asfloat(uint4(state.Load2(pool),state.Load2(sprayReject(cells()))));
        totalsHeader.detail=asfloat(state.Load4(pool+16));
        totalsHeader.peak=asfloat(state.Load4(pool+32));
        uint4 stats=state.Load4(statsBase(cells()));
        totalsHeader.mask=stats.x;totalsHeader.slot=stats.y;totalsHeader.upper=asfloat(stats.zw);
        summary[summaryStride*rows]=totalsHeader;
        pool=fallBase(cells(),hIn);
        totalsHeader.flow=asfloat(state.Load4(pool));
        totalsHeader.detail=asfloat(state.Load4(pool+16));
        totalsHeader.peak=asfloat(state.Load4(pool+32));
        uint4 counts=state.Load4(pool+48);
        totalsHeader.mask=counts.x;totalsHeader.slot=counts.y;totalsHeader.upper=asfloat(counts.zw);
        summary[summaryStride*rows+1]=totalsHeader;
    }
#else
    summary[bx+summaryStride*bz]=totals;
#endif
}

// Clear the structure footprints before Footprint writes them.
[numthreads(64, 1, 1)]
void ClearBlocks(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 65535u * 64u * id.y;
    if (i >= cells()) return;
    state.Store(4 * (BLOCK_LO * cells() + i), 0xffffffffu);
    state.Store(4 * (BLOCK_HI * cells() + i), 0u);
#ifdef CROWN_WATER_LAYERS
    state.Store(4 * (RAW_LO * cells() + i), 0xffffffffu);
    state.Store(4 * (RAW_HI * cells() + i), 0u);
    state.Store(4 * (UPPER_FLOOR * cells() + i), 0u);
    state.Store(4 * (CONTACT_MASK * cells() + i), 0u);
    state.Store(4 * (UPPER_MASK * cells() + i), 0u);
    state.Store(4 * (EDGE_X1 * cells() + i), 0u);
    state.Store(4 * (EDGE_Z0 * cells() + i), 0u);
    state.Store(4 * (EDGE_Z1 * cells() + i), 0u);
#endif
}

// Standing fracture cells (owner 0) raster their box into the columns whose
// centres they cover: the lowest solid bottom and the highest top per
// column (sortable keys, as crown_ground.hlsl). Runs when the material
// changes; the Fracture device binds its own buffers here.
struct Tile {   // fracture_skin.hlsl
    float3 lo; uint base;
    float3 pitch; uint cluster;
    float3 hi; uint level;
    uint3 n; uint count;
    uint foot, mask, source, structure;
};
StructuredBuffer<Tile> tiles : register(t2);
StructuredBuffer<uint> cellTiles : register(t3);
StructuredBuffer<uint> owners : register(t4);
uint key(float f) { uint u = asuint(f); return u ^ ((u & 0x80000000u) != 0u ? 0xffffffffu : 0x80000000u); }
[numthreads(128, 1, 1)]
void Footprint(uint3 g : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint id = (g.x + 65535u * g.y) * 128u + lane;
    if (id >= unused0 || owners[id] != 0u) return;
    const Tile t = tiles[cellTiles[id]];
    const uint local = id - t.base;
    const uint3 p = uint3(local % t.n.x, local / (t.n.x * t.n.z), (local / t.n.x) % t.n.z);
    const float3 lo = t.lo + t.pitch * float3(p), hi = lo + t.pitch;
    const float2 origin = float2(originX, originZ);
    // Every column whose square the cell overlaps (by more than 2 cm), not
    // just the one under its centre: a thin wall or a seam between two
    // blocks must not leave a wet column inside a building.
    int2 a = (int2)floor((lo.xz + 0.02f - origin) / pitch + 0.5f), b = (int2)floor((hi.xz - 0.02f - origin) / pitch + 0.5f);
    b = max(b, a); b = min(b, a + 3);
    const uint kl = key(lo.y), kh = key(hi.y);
    for (int z = a.y; z <= b.y; ++z)
        for (int x = a.x; x <= b.x; ++x) {
            if (x < 0 || z < 0 || x >= (int)nx || z >= (int)nz) continue;
            const uint i = at(uint(x), uint(z));
            uint old;
#ifdef CROWN_WATER_LAYERS
            float g=ground[i];
            if(hi.y<=g+.04)continue;
            float2 edge=origin+(float2(x,z)-.5)*pitch;
            float2 lower=(lo.xz-edge)*(4/pitch),upper=(hi.xz-edge)*(4/pitch);
            uint2 r0=uint2(clamp(floor(lower+.08),0,3));
            uint2 r1=max(r0,uint2(clamp(floor(upper-.08),0,3)));
            uint cover=RectMask(r0.x,r0.y,r1.x,r1.y);
            // Two transverse samples on each positive face. A post can
            // cover one probe. A continuous kerb spans both, even when
            // it was assembled from separate destructible solids.
            if(upper.x>=3.98){
                if(lower.y<=1&&upper.y>=1)state.InterlockedMax(4*(EDGE_X0*cells()+i),kh,old);
                if(lower.y<=3&&upper.y>=3)state.InterlockedMax(4*(EDGE_X1*cells()+i),kh,old);
            }
            if(upper.y>=3.98){
                if(lower.x<=1&&upper.x>=1)state.InterlockedMax(4*(EDGE_Z0*cells()+i),kh,old);
                if(lower.x<=3&&upper.x>=3)state.InterlockedMax(4*(EDGE_Z1*cells()+i),kh,old);
            }
            if(lo.y<=g+max(.09,.095*pitch)){
                state.InterlockedOr(4*(CONTACT_MASK*cells()+i),cover,old);
                // BLOCK_LO is free until CloseSeams. Retain the highest
                // ground contact separately from an overhead span.
                state.InterlockedMin(4*(BLOCK_LO*cells()+i),~kh,old);
            }
            // Partial overlap at a corner does not promote the highest
            // point of the neighbouring building into this water column.
            if(cover&0x660u){
                state.InterlockedMin(4*(RAW_LO*cells()+i),kl,old);
                state.InterlockedMax(4*(RAW_HI*cells()+i),kh,old);
            }
            // A thin wall along the perimeter can block all four samples
            // without touching the centre. Its crest is still finite.
            state.InterlockedMax(4*(BLOCK_HI*cells()+i),kh,old);
            state.InterlockedOr(4*(UPPER_MASK*cells()+i),cover,old);
#else
            state.InterlockedMin(4 * (BLOCK_LO * cells() + i), kl, old);
            state.InterlockedMax(4 * (BLOCK_HI * cells() + i), kh, old);
#endif
        }
}

#ifndef CROWN_WATER_LAYERS
// After Footprint: a dry column between two blocked ones (west and east,
// or north and south) is closed too, so a one-column seam never leaks.
bool blockedAt(uint i, out uint lo, out uint hi) {
    lo = state.Load(4 * (BLOCK_LO * cells() + i));
    hi = state.Load(4 * (BLOCK_HI * cells() + i));
    return lo != 0xffffffffu && unkey(lo) < ground[i] + 1.5f;
}
[numthreads(8, 8, 1)]
void CloseSeams(uint3 id : SV_DispatchThreadID) {
    const uint x = id.x, z = id.y;
    if(x>=nx||z>=nz)return;
    const uint i = at(x, z);
    uint lo, hi, la, ha, lb, hb;
    bool solid=blockedAt(i,lo,hi);
    if (solid||x==0||z==0||x+1>=nx||z+1>=nz)return;
    bool closed = false;
    if (blockedAt(i - 1, la, ha) && blockedAt(i + 1, lb, hb)) closed = true;
    else if (blockedAt(i - nx, la, ha) && blockedAt(i + nx, lb, hb)) closed = true;
    if (!closed) return;
    // The lower of the two roofs, from the lower of the two bottoms.
    state.Store(4 * (BLOCK_LO * cells() + i), min(la, lb));
    state.Store(4 * (BLOCK_HI * cells() + i), min(ha, hb));
}

#else
[numthreads(8,8,1)]
void CloseSeams(uint3 id:SV_DispatchThreadID){
    if(id.x>=nx||id.y>=nz)return;
    uint i=at(id.x,id.y);
    uint contact=state.Load(4*(CONTACT_MASK*cells()+i));
    uint cover=state.Load(4*(UPPER_MASK*cells()+i));
    uint lo=state.Load(4*(RAW_LO*cells()+i)),hi=state.Load(4*(RAW_HI*cells()+i));
    bool blocked=Sealed(contact);
    // Preserve the open direction between jambs. RAW_LO is sampled
    // only in the central rectangle. It must confirm actual headroom.
    if(blocked&&lo!=0xffffffffu&&unkey(lo)>ground[i]+.09&&WidePatch(cover&~contact)){
        uint axis=Passage(contact);
        if(axis){
            blocked=false;
            state.Store(4*(CONTACT_MASK*cells()+i),contact|(axis<<16u));
        }
    }
    if(blocked&&hi==0u)hi=state.Load(4*(BLOCK_HI*cells()+i));
    // An isolated protrusion rising out of the terrain does not own
    // another free surface above the same open column.
    bool upper=hi!=0&&CarriesUpper(cover,contact)&&(blocked||
        (lo!=0xffffffffu&&unkey(lo)>ground[i]+.09));
    uint cap=blocked?0u:upper&&unkey(lo)>ground[i]+.09?lo:0xffffffffu;
    if(contact&&!blocked){
        // A post can intercept spray without becoming a hydraulic dam.
        // Never project a deck onto the bed as a spray obstacle.
        uint top=upper?~state.Load(4*(BLOCK_LO*cells()+i)):state.Load(4*(BLOCK_HI*cells()+i));
        float obstacle=top?max(0.,unkey(top)-ground[i]):0.;
        state.Store(4*(UPPER_MASK*cells()+i),cover|(f32tof16(obstacle)<<16u));
    }
    state.Store(4*(BLOCK_LO*cells()+i),cap);
    uint sx=min(state.Load(4*(EDGE_X0*cells()+i)),state.Load(4*(EDGE_X1*cells()+i)));
    uint sz=min(state.Load(4*(EDGE_Z0*cells()+i)),state.Load(4*(EDGE_Z1*cells()+i)));
    state.Store(4*(SILLS*cells()+i),packValues(float2(sx?unkey(sx):waterDryLevel,sz?unkey(sz):waterDryLevel)));
    state.Store(4*(UPPER_FLOOR*cells()+i),upper?hi:0u);
}
#endif

// Empty every flow field (the structure footprints are ClearBlocks').
[numthreads(64, 1, 1)]
void Reset(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 65535u * 64u * id.y;
    if (i >= cells()) return;
    for (uint f = 0; f < 9; ++f) S(f, i, 0.f);
#ifdef CROWN_WATER_LAYERS
    for(uint j=OVER;j<=FOAM;++j)S(j,i,0.f);
    S(LEVEL,i,ground[i]);
    S(RESERVE,i,.012);
    for(uint k=RETURN;k<WATER_FIELDS;++k)S(k,i,0);
    for(uint r=i;r<wavePages*64u;r+=cells())state.Store(waveForce(cells(),r),0);
    if(!i){
        clearDrops(dropBase(cells(),0));clearDrops(dropBase(cells(),1));
        clearFalls(fallBase(cells(),0));clearFalls(fallBase(cells(),1));
        state.Store4(statsBase(cells()),0);
        state.Store2(sprayReject(cells()),0);
    }
#endif
}

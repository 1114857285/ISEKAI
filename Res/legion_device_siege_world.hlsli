#ifndef ISEKAI_LEGION_DEVICE_SIEGE_WORLD
#define ISEKAI_LEGION_DEVICE_SIEGE_WORLD

// KinematicFallbackPhysicsBackend::ExportLegionSiegeSnapshot. Field snapshots
// remain dense and capped at 512. In a castle row zero is the terrain header,
// followed by revision, raw heights, grid cells, native bodies (+ rotations)
// and packed references. Only the device kernels include this adapter.
bool SiegeWorld(uint rows) { return rows > 512u; }

uint2 SiegeCell(MotionBody header, float2 xz) {
    return uint2(clamp((xz-header.center.xz)/header.half.y,0.f,header.half.z-1.f));
}
uint3 SiegeBucket(uint2 cell, MotionBody h) {
    MotionBody bucket=motionBodies[h.pad1+cell.x+cell.y*uint(h.half.z)];
    return uint3(bucket.ownerLo,bucket.pad0,bucket.ownerHi);
}
uint SiegeBodyIndex(uint at) {
    MotionBody ref=motionBodies[at>>2];
    return uint4(ref.ownerHi,ref.pad0,ref.pad1,ref.pad2)[at&3u];
}
// XY = half-open span. Z = 0 for a dense span, 1 for a bucket. A capsule
// which crosses the 1m padded boundary must not inherit the short-query proof.
uint3 SiegeSweepSpan(float2 start,float2 delta,float2 radius,uint rows) {
    [branch] if (!SiegeWorld(rows)) return uint3(0,rows,0);
    MotionBody h=motionBodies[0];
    uint side=uint(h.half.z);
    float2 mid=start+.5f*delta;
    uint2 cell=SiegeCell(h,mid);
    float2 middle=h.center.xz+(float2(cell)+.5f)*h.half.y;
    if (all(abs(mid-middle)+.5f*abs(delta)+radius<=.5f*h.half.y+1.f))
        return uint3(SiegeBucket(cell,h).yz,1u);
    return uint3(h.pad1+side*side,motionBodies[h.pad1].pad1,0u);
}
float3 SiegeRotate(float3 v,float4 q) {
    float3 t=2.f*cross(q.xyz,v);
    return v+q.w*t+cross(q.xyz,t);
}
bool SiegeRayBody(MotionBody b,float3 start,float3 dir,float range,out float t,out float3 normal) {
    if (!b.pad0) return MotionRayBox(start,dir,b.center,b.half,range,t,normal);
    // The native ray resolves a rotated static support in its local frame.
    // Blockers still use the same world AABB as the native walking sweep.
    MotionBody rotation=motionBodies[b.pad0];
    float4 q=float4(rotation.center,rotation.half.x);
    float4 inverse=float4(-q.xyz,q.w);
    float3 face;
    bool hit=MotionRayBox(SiegeRotate(start-b.center,inverse),SiegeRotate(dir,inverse),
        0.f,b.half,range,t,face);
    normal=SiegeRotate(face,q);
    return hit;
}

// Twelve raw floats per row, including the bit-cast integer fields. Retain
// world metres and the actual grid origin (not the visible terrain's center).
float SiegeSample(uint base,uint offset) {
    MotionBody r=motionBodies[base+offset/12u];
    uint i=offset%12u;
    float4 v=i<4u ? float4(r.center,asfloat(r.role)) :
        i<8u ? float4(r.half,asfloat(r.ownerLo)) : asfloat(uint4(r.ownerHi,r.pad0,r.pad1,r.pad2));
    return v[i&3u];
}
float SiegeHeight(MotionBody h,float2 grid) {
    uint n=h.pad0;
    uint2 lo=uint2(clamp(grid,0.f,float(n-1u)));
    uint2 hi=min(lo+1u,n-1u);
    float2 f=grid-float2(lo);
    float a=SiegeSample(h.pad2,lo.y*n+lo.x);
    float b=SiegeSample(h.pad2,lo.y*n+hi.x);
    float c=SiegeSample(h.pad2,hi.y*n+lo.x);
    float d=SiegeSample(h.pad2,hi.y*n+hi.x);
    // WalkableHeightfieldTriangle: 00--11 diagonal, not bilinear filtering.
    precise float height=a+(f.y>=f.x ? (d-c)*f.x+(c-a)*f.y : (b-a)*f.x+(d-b)*f.y);
    return h.center.y+height;
}
bool SiegeTerrainAt(MotionBody h,float2 xz,out float height) {
    float2 grid=(xz-h.center.xz)/h.half.x;
    height=0.f;
    if (any(grid<0.f) || any(grid>float(h.pad0-1u))) return false;
    height=SiegeHeight(h,grid);
    return true;
}
float SiegeNormalY(MotionBody h,float2 xz) {
    float spacing=h.half.x, delta=max(spacing,.001f);
    float2 low=max(h.center.xz,xz-delta);
    float2 high=min(h.center.xz+float(h.pad0-1u)*spacing,xz+delta);
    if (any(high<=low)) return 1.f;
    float2 g=(xz-h.center.xz)/spacing;
    float2 a=(low-h.center.xz)/spacing, b=(high-h.center.xz)/spacing;
    float dx=SiegeHeight(h,float2(b.x,g.y))-SiegeHeight(h,float2(a.x,g.y));
    float dz=SiegeHeight(h,float2(g.x,b.y))-SiegeHeight(h,float2(g.x,a.y));
    float2 slope=float2(dx,dz)/(high-low);
    return rsqrt(1.f+dot(slope,slope));
}

// Native ground-only ray. Ordered solid hits win ties against terrain. A
// vertical query holds XZ fixed, so sample the real triangle once and reuse
// the existing bisection/tolerance code for this particular height column.
bool SiegeFloor(float3 start,float range,uint actor,uint other,out float floorY,out float normalY) {
    MotionBody h=motionBodies[0];
    uint2 span=SiegeBucket(SiegeCell(h,start.xz),h).xy;
    float best=MotionFloatMax;
    floorY=start.y;
    normalY=0.f;
    uint owner=0u;
    [loop] for (uint n=span.x; n<span.y; ++n) {
        MotionBody b=motionBodies[SiegeBodyIndex(n)];
        if (b.role || (!b.ownerHi && (b.ownerLo==actor || (other && b.ownerLo==other)))) continue;
        float t; float3 normal;
        if (!SiegeRayBody(b,start,float3(0,-1,0),range,t,normal) || t>=best) continue;
        floorY=start.y-t; normalY=normal.y; best=t;
        owner=b.ownerHi|b.ownerLo;
    }
    float terrainY;
    if (SiegeTerrainAt(h,start.xz,terrainY) && terrainY<=start.y+.002f && terrainY>=start.y-range-.002f) {
        MotionBody column=(MotionBody)0;
        column.center=float3(start.x,terrainY,start.z);
        column.pad0=asuint(h.half.x);
        float t;
        if (MotionFlatTerrainRay(column,start,range,t) && t<best) {
            floorY=terrainY;
            normalY=SiegeNormalY(h,start.xz);
            owner=h.ownerLo|h.ownerHi;
        }
    }
    return owner!=0u;
}

// A cut deck remains Ground but the retained masonry under it is still Wall.
// Only its actual upper face can catch a descending foot. Never use the
// inflated sweep box, a wall's vertical face, or a ray's "inside" hit at t=0
// as a new floor. Walking and combat clearance still see the original wall.
bool SiegeBlockerTop(float2 xz,float fromY,float toY,uint actor,out float y) {
    MotionBody h=motionBodies[0];
    uint2 span=SiegeBucket(SiegeCell(h,xz),h).yz;
    y=-MotionFloatMax;
    [loop] for (uint n=span.x;n<span.y;++n) {
        MotionBody b=motionBodies[SiegeBodyIndex(n)];
        if (b.role!=1u || (!b.ownerHi && b.ownerLo==actor) ||
            any(abs(xz-b.center.xz)>b.half.xz)) continue;
        float top=b.center.y+b.half.y;
        if (top<=fromY+.001f && top>=toY-.001f) y=max(y,top);
    }
    return y!=-MotionFloatMax;
}

// IsekaiCastleDeckContact::IsStandingContactFloor. A separation is not a
// climbing command: it cannot change the standing floor or carry across a gap.
bool SiegeStanding(float3 root,uint actor,uint driver,out float y) {
    float ny;
    bool hit=SiegeFloor(root+float3(0,.12f,0),.26f,actor,driver,y,ny);
    float rise=y-root.y;
    return hit && ny>=.65f && rise<=.075f && rise>=-.090f;
}

// SupportedContactShare: at most eight 18cm increments; at the first edge
// bisect four times, retain the 18mm margin, and check that last point too.
// Use one probe site throughout to keep the inlined SM5 contact solver small.
float SiegeSupportedShare(float3 root,float2 dir,float travel,uint actor) {
    if (travel<=.00001f) return 0.f;
    float limit=min(travel,.18f*8.f),good=0.f,bad=0.f,at=0.f;
    uint refinements=0u;
    bool last=false;
    [loop] for (uint probe=0u;probe<14u;++probe) {
        float y;
        bool supported=SiegeStanding(root+float3(dir.x,0,dir.y)*at,actor,0u,y);
        if (last) return supported?at:0.f;
        if (probe==0u && !supported) return travel; // already off the deck
        if (supported) good=at;
        else bad=at;
        if (bad>0.f) {
            if (refinements==4u) {
                last=true;
                at=max(0.f,good-.018f);
                if (at<=.00001f) return at;
            } else {
                ++refinements;
                at=(good+bad)*.5f;
            }
        } else {
            if (at>=limit) return limit;
            at=min(limit,.18f*float(probe+1u));
        }
    }
    return 0.f;
}

// RaycastTerrain uses at least sixteen intervals and refines the first
// transition. The same ray is used for line of sight and in-flight segments.
bool SiegeRayTerrain(MotionBody h,float3 start,float3 dir,float range,out float t) {
    uint steps=min(256u,max(16u,uint(range/max(h.half.x,.25f))+1u));
    t=0.f;
    bool valid=false;
    float previous=0.f,previousDiff=0.f;
    [loop] for (uint n=0u;n<=steps;++n) {
        precise float d=range*float(n)/float(steps);
        precise float3 p=start+dir*d;
        float y;
        if (!SiegeTerrainAt(h,p.xz,y)) { valid=false; continue; }
        float diff=p.y-y;
        if (abs(diff)<=.002f || (valid && previousDiff>0.f && diff<=0.f)) {
            float lo=valid?previous:d,hi=d;
            [loop] for (uint j=0u;j<8u;++j) {
                float mid=.5f*(lo+hi);
                float3 q=start+dir*mid;
                float height;
                if (!SiegeTerrainAt(h,q.xz,height) || q.y>height) lo=mid;
                else hi=mid;
            }
            t=.5f*(lo+hi);
            return true;
        }
        valid=true; previous=d; previousDiff=diff;
    }
    return false;
}

float SiegeWorldHit(float3 a,float3 b,float3 d,float range,uint source,uint destination) {
    MotionBody h=motionBodies[0];
    uint2 low=SiegeCell(h,min(a.xz,b.xz)),high=SiegeCell(h,max(a.xz,b.xz));
    float closest=MotionFloatMax;
    [loop] for (uint z=low.y;z<=high.y;++z) {
        [loop] for (uint x=low.x;x<=high.x;++x) {
            uint2 span=SiegeBucket(uint2(x,z),h).xz;
            [loop] for (uint n=span.x;n<span.y;++n) {
                MotionBody body=motionBodies[SiegeBodyIndex(n)];
                if (!body.ownerHi && (body.ownerLo==source || (destination && body.ownerLo==destination))) continue;
                float t; float3 normal;
                if (SiegeRayBody(body,a,d,range,t,normal)) closest=min(closest,t);
            }
        }
    }
    float t;
    if (SiegeRayTerrain(h,a,d,range,t)) closest=min(closest,t);
    return closest;
}

#endif

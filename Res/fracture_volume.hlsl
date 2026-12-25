// AI_NAV_FRACTURE_DEVICE
// Ragged volume atlas: each row is a contiguous 3-D image x + nx*(z+nz*y).
// No padded city-sized 3D texture or per-voxel host draw calls.
struct Tile {
    float3 lo; uint base;
    float3 pitch; uint cluster;
    float3 hi; uint level;
    uint3 n; uint count;
    uint foot, mask, source, unused;
};
struct Body {
    float3 p; float age;
    float3 velocity; float life;
    float3 omega; float invMass;
    float4 rotation;
    float3 extent; uint bits;
    float3 pitch; uint flags;
    float3 com; float shade;
};
struct Instance {
    float4 x,y,z,origin,normalX,normalY,normalZ,normalW;
    float4 color,material,uv,uvClamp,stain;
};
cbuffer Command:register(b0) {
    float3 brush; float roughness;
    float3 radii; uint seed;
    float3 contact; uint revision;
    float3 hitNormal; uint retirePanel;
    uint total, tileCount, bondCount, blockCount;
    float3 land; float landPitch;
    uint2 landSize; uint clusterCount, maxBodies;
    float3 origin; float dt;
    uint stage, firstEdit, indexCount, blockMaterial;
};
StructuredBuffer<Tile> tiles:register(t0);
StructuredBuffer<uint2> work:register(t1);
StructuredBuffer<uint4> bonds:register(t2);
StructuredBuffer<float> foundation:register(t3);
StructuredBuffer<float> heights:register(t4);
StructuredBuffer<Body> before:register(t5);
globallycoherent RWStructuredBuffer<uint> parent:register(u0);
RWStructuredBuffer<uint> supported:register(u1);
RWStructuredBuffer<uint2> masks:register(u2);
RWStructuredBuffer<uint> events:register(u3);
RWStructuredBuffer<Body> bodies:register(u4);
RWByteAddressBuffer args:register(u5);
RWStructuredBuffer<Instance> instances:register(u6);
RWStructuredBuffer<uint> meter:register(u7);
static const uint air=0xffffffffu, cut=0xfffffffeu;
static const uint header=8u;
// Gravity scratch is a short-lived moving section of the volume, not a
// second editable world. Bits 0/1: solid before/after the strike; bit 2:
// founded; bit 3: release. Only stress uses this conservative resampling;
// weapon contact, authoritative occupancy and final bonds use exact cells.
static const uint sectionSize=64u, plane=4096u, scratch=plane*sectionSize;
static const uint loose=0xfffffffdu;
float sectionPitch() {return max(.38f,max(radii.x,max(radii.y,radii.z))/14.f);}
float3 sectionMin() {
    float s=sectionPitch();
    return (floor(brush/s)-float3(32,23,32))*s;
}
uint sectionAt(int3 q) {
    return total+q.x+q.z*64+q.y*plane;
}
int3 sectionPos(float3 p){return (int3)floor((p-sectionMin())/sectionPitch());}

uint hashBits(uint k) {
    k^=k>>16;k*=0x7feb352du;k^=k>>15;k*=0x846ca68bu;return k^(k>>16);
}
uint key(float f) {return asuint((int)clamp(floor(f*8),-1.e8f,1.e8f));}
float random01(uint k) {return (hashBits(k)&0x00ffffffu)/16777216.f;}
uint3 coord(uint local,Tile t) {return uint3(local%t.n.x,local/t.n.x/t.n.z,(local/t.n.x)%t.n.z);}
uint address(Tile t,uint3 p) {return t.base+p.x+t.n.x*(p.z+t.n.z*p.y);}
uint cluster(Tile t,uint3 c) {
    uint3 n=(t.n+2u)/3u;
    return t.cluster+c.x+n.x*(c.z+n.z*c.y);
}
bool cell(uint3 group,uint lane,out Tile t,out uint id,out uint3 p) {
    uint block=group.x+4096u*group.y;
    uint2 where=work[min(block,blockCount-1u)];
    t=tiles[where.x];
    uint local=where.y+lane;
    id=t.base+min(local,t.count-1u);
    p=coord(id-t.base,t);
    return block<blockCount && local<t.count;
}
bool unmounted(Tile t) {
    return (t.mask & 1u)!=0u || ((retirePanel&1u) && (t.mask&2u));
}

[numthreads(128,1,1)]
void Reset(uint id:SV_DispatchThreadID) {
    if(id<scratch)supported[total+id]=0;
    if(id<header)events[id]=id==5u?revision:0u;
    if(id<clusterCount)masks[id]=0u;
    if(id<maxBodies && firstEdit)bodies[id]=(Body)0;
    if(id<16)meter[id]=0u;
}

void rasterCell(Tile t,uint3 p,float3 lo,float3 hi,bool changed) {
    // Resample compact voxels once. A coarser producer may cover several
    // samples. Keep thin copings and posts even between two sample centres.
    int3 c=sectionPos(.5f*(lo+hi));
    if(any(c<0)||any(c>=64))return;
    uint flags=changed?1u:3u;
    if(t.level==0u) {
        if(lo.y<=foundation[t.foot+p.z*t.n.x+p.x])flags|=4u;
    }
    int3 a=min(c,(int3)ceil((lo-sectionMin())/sectionPitch()-.5f));
    int3 b=max(c,(int3)ceil((hi-sectionMin())/sectionPitch()-.5f)-1);
    a=max(a,0);b=min(b,63);
    [loop] for(int y=a.y;y<=b.y;++y)
    [loop] for(int z=a.z;z<=b.z;++z)
    [loop] for(int x=a.x;x<=b.x;++x)
        InterlockedOr(supported[sectionAt(int3(x,y,z))],flags);
}

// Vertical compression is cheap. Carry the two ground paths independently.
// A pre-existing arch is not considered a new failure when a remote wall
// changes. Placing a sample between bricks does not terminate support.
[numthreads(8,8,1)]
void Columns(uint3 thread:SV_DispatchThreadID) {
    if(!events[1])return;
    uint through=3u;
    uint i=sectionAt(int3(thread.x,0,thread.y));
    [loop] for(uint row=0u;row<64u;++row,i+=plane) {
        uint s=supported[i];
        if(s&4u)through=3u;
        through&=s;
        supported[i]=s|(through<<4u);
    }
}
// Narrow-strip approximation, per unit breadth. Gravity moment scales
// as h * L^2, bending capacity as section_depth^2, shear as section_depth.
// Distances are measured to a real pier, not to the nearest wall endpoint.
// The strength constants are gameplay material ratios in local metres.
bool bears(int3 root,int2 stride,int layers) {
    float cellM=sectionPitch(), span=0.f;
    float massDepth=float(layers)*cellM;
    float minSection=massDepth;
    [loop] for(int k=1;k<=20;++k) {
        int2 across=root.xz+k*stride;
        if(any(across<0)||any(across>=64))return true; // unknown beyond the section
        uint i=sectionAt(int3(across.x,root.y,across.y));
        uint count=0,grounded=0;
        [loop] for(int j=0;j<layers;++j) {
            uint s=supported[i+j*plane];
            count+=(s>>1u)&1u;
            grounded+=(s>>5u)&1u;
        }
        if(!count)return false;
        minSection=min(minSection,float(count)*cellM);
        span+=cellM*length((float2)stride);
        float moment=massDepth*span*span;
        float shear=massDepth*span;
        if(moment>minSection*minSection*3.1f || shear>minSection*4.1f)return false;
        if(grounded)return true;
    }
    return true;
}

[numthreads(8,8,1)]
void Gravity(uint3 thread:SV_DispatchThreadID) {
    uint2 broken=0;
    int3 q=int3(thread.x,0,thread.y);
    int start=-1;
    [loop] for(int y=0;y<=64;++y) {
        uint s=0;
        if(y<64) s=supported[sectionAt(q)+y*plane];
        // This column used to reach the foundation. It still has a mass
        // above the cut, but now depends on lateral bonds.
        if((s&50u)==18u) {
            if(start<0)start=y;
            continue;
        }
        if(start<0)continue;
        bool stable=false;
        [loop] for(uint j=0;j<8;++j) {
            int2 step=(j<4u)?((j&1u)?int2(0,1):int2(1,0)):int2(1,(j&1u)?1:-1);
            if(bears(int3(q.x,start,q.z),(j&2u)?-step:step,y-start)) {stable=true;break;}
        }
        if(!stable) {
            [loop] for(int r=start;r<y;++r) {
                if(r<32)broken.x|=1u<<r;
                else broken.y|=1u<<(r-32);
            }
        }
        start=-1;
    }
    masks[clusterCount+thread.x+thread.y*64u]=broken;
}

[numthreads(128,1,1)]
void YieldSpan(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p))return;
    if(parent[i]>=loose)return;
    int3 c=sectionPos(t.lo+(float3(p)+.5f)*t.pitch);
    if(any(c<0)||any(c>=64))return;
    uint2 broken=masks[clusterCount+c.x+c.z*64];
    if(((c.y<32?broken.x:broken.y)>>(c.y&31))&1u) {
        parent[i]=loose;
        InterlockedAdd(meter[6],1u);
    }
}

[numthreads(128,1,1)]
void Carve(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p))return;
    supported[i]=0u;
    if(unmounted(t) || (!firstEdit && parent[i]==air)){parent[i]=air;return;}
    float3 lo=t.lo+float3(p)*t.pitch;
    float3 hi=min(t.hi,lo+t.pitch);
    float3 d=(clamp(brush,lo,hi)-brush)/radii;
    float distanceSq=dot(d,d);
    bool changed=false;
    if(distanceSq<1.6f) {
        uint k=hashBits(key(lo.x)^hashBits(key(lo.y))^hashBits(key(lo.z)*101u)^seed);
        float r=1.f+roughness*(float(k&65535u)/32767.5f-1.f);
        changed=distanceSq<r*r;
    }
    rasterCell(t,p,lo,hi,changed);
    parent[i]=changed?cut:i;
    if(changed)InterlockedAdd(events[1],1);
}

// Monotone linking (Jaiganesh & Burtscher HPDC '18). No global spin
// barrier: losing a root race always decreases the candidate label.
uint findRoot(uint x) {
    uint a=parent[x];
    [loop] for(uint i=0;i<4096u && a<x;++i) {
        x=a; a=parent[x];
    }
    if(a<x)InterlockedOr(events[3],1u);
    return a;
}
void bond(uint a,uint b) {
    if(parent[b]>=loose)return;
    [allow_uav_condition] for(uint k=0;k<512u;++k) {
        a=findRoot(a); b=findRoot(b);
        if(a==b || max(a,b)>=loose)return;
        uint lo=min(a,b),hi=max(a,b),old;
        InterlockedCompareExchange(parent[hi],hi,lo,old);
        if(hi==old)return;
        a=lo; b=old;
    }
    InterlockedOr(events[3],2u);
}

[numthreads(128,1,1)]
void Link(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p))return;
    if(parent[i]>=loose)return;
    if(p.x)bond(i,i-1);
    if(p.z)bond(i,i-t.n.x);
    if(p.y)bond(i,i-t.n.x*t.n.z);
}

[numthreads(128,1,1)]
void Stitch(uint i:SV_DispatchThreadID) {
    if(i>=bondCount)return;
    uint4 b=bonds[i];
    if((b.z&3u)==(b.z>>2u) && parent[b.x]<loose)bond(b.x,b.y);
}
[numthreads(128,1,1)]
void Root(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p))return;
    if(parent[i]>=loose)return;
    uint root=findRoot(i);
    if(root>=total){InterlockedOr(events[3],4);return;}
    parent[i]=root;
    // Only foundation tiles own samples. Do not issue a root-SRV load at
    // the would-be foot of a mounted detail (SM5 logical ops are eager).
    if(t.level!=0)return;
    if(t.lo.y+p.y*t.pitch.y<=foundation[t.foot+p.z*t.n.x+p.x])
        InterlockedOr(supported[root],1u);
}
[numthreads(128,1,1)]
void Propagate(uint i:SV_DispatchThreadID) {
    if(i>=bondCount)return;
    uint4 b=bonds[i];
    if((b.z&3u)>=stage || (b.z>>2u)!=stage)return;
    uint a=parent[b.x],c=parent[b.y];
    if(a>=total || c>=total)return;
    if(supported[a])InterlockedOr(supported[c],1u);
}

[numthreads(128,1,1)]
void Remove(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p))return;
    uint r=parent[i];
    if(r==air)return;
    bool island=r!=cut;
    if(island) {
        if(events[1]==0u)return;
        if(r!=loose){if(supported[r])return;}
        InterlockedAdd(events[2],1u);
    }
    parent[i]=air;
    uint slot;
    InterlockedAdd(events[0],1u,slot);
    events[header+slot]=i|(island?0x80000000u:0u);
    uint c=cluster(t,p/3u);
    uint bit=1u<<((p.x%3u)+3u*(p.z%3u)+9u*(p.y%3u));
    if(island && (retirePanel&2u) && r!=loose)return; // drawn as intact falling solid
    if(island)InterlockedOr(masks[c].y,bit);
    else InterlockedOr(masks[c].x,bit);
}
float3 rotateQ(float4 q,float3 p) {return p+2.f*cross(q.xyz,cross(q.xyz,p)+q.w*p);}
float3 gridPoint(uint i) {return float3(i%3u,i/9u,(i/3u)%3u)+.5f;}
float3 directionOr(float3 v,float3 fallback) {
    float s=dot(v,v);
    return s>1.e-9f?v*rsqrt(s):fallback;
}

// Use the actual bits of a detached 3x3x3 fragment, not a billboard or
// a pre-authored broken wall. Reserve pool space for structural failures.
[numthreads(128,1,1)]
void Birth(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!cell(group,lane,t,i,p) || any((p%3u)!=0u))return;
    const uint c=cluster(t,p/3u);
    const uint2 lost=masks[c];
    if(!(lost.x|lost.y))return;
    bool collapse=lost.y!=0u;
    uint k=hashBits(c+revision*17717u);
    uint bits=collapse?lost.y:lost.x;
    // The pulverised centre becomes finer chips. A suspended piece is
    // never randomly thinned. Use the surviving shape's actual centroid.
    if(!collapse) {
        bits&=hashBits(k+11u)&hashBits(k+14u);
        if(!bits)bits=1u<<firstbitlow(lost.x);
    }
    uint ordinal;
    InterlockedAdd(events[collapse?6u:4u],1u,ordinal);
    uint halfPool=maxBodies/2u;
    if(ordinal>=halfPool) {InterlockedAdd(events[7],1u);return;}
    uint id=(revision*139u+ordinal)%halfPool+(collapse?halfPool:0u);
    float3 sum=0,l=3,hi=0;
    for(uint rem=bits;rem!=0;rem&=rem-1u) {
        float3 v=gridPoint(firstbitlow(rem));sum+=v;l=min(l,v-.5f);hi=max(hi,v+.5f);
    }
    float count=(float)countbits(bits);
    float3 com=sum/count;
    Body a=(Body)0;
    a.bits=bits;
    a.p=t.lo+(float3(p)+com)*t.pitch;
    a.pitch=t.pitch*(collapse?1.f:.64f);
    a.com=com;
    a.extent=max(float3(.025f,.025f,.025f),a.pitch*max(com-l,hi-com));
    a.flags=collapse?1u:0u;
    a.shade=.66f+.42f*random01(k+1u);
    a.rotation=float4(0,0,0,1);
    a.life=collapse?10.f+random01(k+2u)*3.f:2.8f+random01(k+3u)*1.6f;
    a.invMass=rcp(max(.012f,count*a.pitch.x*a.pitch.y*a.pitch.z));
    float3 noise=float3(random01(k+4),random01(k+5),random01(k+6))*2.f-1.f;
    float3 off=a.p-contact;
    float depth=-dot(hitNormal,off);
    float3 radial=directionOr(off+hitNormal*depth+noise*.6f,hitNormal);
    float power=saturate(1.25f-length((a.p-brush)/radii)*.68f);
    float3 impulse=radial*4.f+hitNormal*((depth<1.75f?1.f:-1.f)*(5.3f+3.8f*random01(k+12u)));
    a.velocity=collapse?(.2f*noise+power*.21f*impulse):power*(impulse+float3(0,5,0));
    a.omega=noise*(collapse?1.5f:8.f);
    bodies[id]=a;
}

float ground(float2 p) {
    float2 q=clamp((p-land.xz)/landPitch,0.f,(float2)(landSize-1u));
    uint2 cellIndex=min((uint2)floor(q),landSize-2u);
    float2 f=q-cellIndex;
    uint i=cellIndex.x+cellIndex.y*landSize.x;
    float a=heights[i],b=heights[i+1],c=heights[i+landSize.x],d=heights[i+landSize.x+1];
    return land.y+a+(f.y>=f.x?(d-c)*f.x+(c-a)*f.y:(b-a)*f.x+(d-b)*f.y);
}

// World-space inverse inertia of the current oriented box. For contact
// impulses keep mass and the lever arm together even on thin pieces.
float3 inverseI(Body a,float3 w) {
    float3 v=rotateQ(float4(-a.rotation.xyz,a.rotation.w),w);
    float3 s=a.extent*a.extent;
    v*=3.f*a.invMass/max(.008f,s.yzx+s.zxy);
    return rotateQ(a.rotation,v);
}
void resolve(inout Body a,float3 r,float3 n,float depth,float3 other,float otherMass) {
    float3 relative=a.velocity+cross(a.omega,r)-other;
    float closing=dot(relative,n);
    float weight=a.invMass/(a.invMass+otherMass);
    a.p+=n*(min(.105f,max(depth-.001f,0.f))*.74f*weight);
    if(closing>=0.f)return;
    float3 torque=cross(r,n);
    float denominator=a.invMass+otherMass+dot(torque,inverseI(a,torque));
    float restitution=closing< -1.1f?.23f:0.f;
    float j=-(1.f+restitution)*closing/denominator;
    float3 lateral=relative-n*closing;
    float3 tangent=directionOr(lateral,float3(0,0,0));
    torque=cross(r,tangent);
    float friction=min(.57f*j,length(lateral)/(a.invMass+otherMass+dot(torque,inverseI(a,torque))));
    float3 impulse=n*j-tangent*friction;
    a.velocity+=a.invMass*impulse;
    a.omega+=inverseI(a,cross(r,impulse));
}

float3 corner(Body a,uint i) {
    float3 signOf=float3((i&1)?1.f:-1.f,(i&2)?1.f:-1.f,(i&4)?1.f:-1.f);
    return rotateQ(a.rotation,signOf*a.extent);
}
bool occupied(Tile t,float3 p) {
    uint3 c=min(t.n-1u,(uint3)(max(0.f,p-t.lo)/t.pitch));
    return all(p>=t.lo)&&all(p<t.hi)&&parent[address(t,c)]!=air;
}

[numthreads(64,1,1)]
void Simulate(uint id:SV_DispatchThreadID) {
    if(id>=maxBodies)return;
    Body a=before[id];
    if(!a.bits){bodies[id]=a;return;}
    a.age+=dt;
    if(a.age>=a.life){bodies[id]=(Body)0;return;}
    a.velocity.y-=18.f*dt;
    a.p+=a.velocity*dt;
    float4 q=a.rotation;
    float4 dq=float4(a.omega*q.w+cross(a.omega,q.xyz),-dot(a.omega,q.xyz));
    a.rotation=normalize(q+dq*(.5f*dt));
    float radius=length(a.extent);
    bool touched=false;
    [branch] if(a.p.y<ground(a.p.xz)+radius+1.f) {
        [loop] for(uint i=0;i<8u;++i) {
            float3 r=corner(a,(i+id)&7u),p=a.p+r;
            float d=ground(p.xz)-p.y;
            if(d>0.f) {
                float h=landPitch*.25f;
                float nx=ground(p.xz-float2(h,0))-ground(p.xz+float2(h,0));
                float nz=ground(p.xz-float2(0,h))-ground(p.xz+float2(0,h));
                resolve(a,r,normalize(float3(nx,2*h,nz)),d,0.f,0.f);
                touched=true;
            }
        }
        if(touched)InterlockedAdd(meter[1],1u);
    }
    // Re-query the resident volume, not the previous intact box. A second
    // strike removes support from already settled pieces too.
    bool bins=(retirePanel&2u)!=0;
    int2 q0=bins?(int2)clamp(floor((a.p.xz-radius-land.xz)/landPitch),0.f,(float2)(landSize-1)):0;
    int2 q1=bins?(int2)clamp(floor((a.p.xz+radius-land.xz)/landPitch),0.f,(float2)(landSize-1)):0;
    uint table=landSize.x*landSize.y;
    [loop] for(int zz=q0.y;zz<=q1.y;zz++)
    [loop] for(int xx=q0.x;xx<=q1.x;xx++) {
      uint row=table+zz*landSize.x+xx;
      uint start=0u,end=tileCount;
      [branch] if(bins){start=asuint(heights[row]);end=asuint(heights[row+1]);}
      [loop] for(uint entry=start;entry<end;++entry) {
        uint ti=entry;
        [branch] if(bins)ti=asuint(heights[table+entry]);
        Tile t=tiles[ti];
        if(unmounted(t)||any(a.p+radius<t.lo)||any(a.p-radius>=t.hi))continue;
        [loop] for(uint c=0;c<8u;++c) {
            float3 r=corner(a,c),p=a.p+r;
            if(!occupied(t,p))continue;
            float3 centre=t.lo+(floor((p-t.lo)/t.pitch)+.5f)*t.pitch;
            float best=1.e5f;
            float3 n=0;
            [unroll] for(uint ax=0;ax<3u;++ax) {
                float3 b=(ax==0?float3(1,0,0):ax==1?float3(0,1,0):float3(0,0,1));
                float3 step=b*t.pitch;
                // Ignore internal voxel faces when resolving a contact.
                float sd=dot(p-centre,b),s=dot(.5f*step,b);
                if(s-sd<best && !occupied(t,centre+step)) {best=s-sd;n=b;}
                if(s+sd<best && !occupied(t,centre-step)) {best=s+sd;n=-b;}
            }
            if(best<1.e4f) {
                resolve(a,r,n,best,0.f,0.f); touched=true;
                InterlockedAdd(meter[2],1u);
            }
        }
    }
    }
    // Small bounded local debris pool. Read the same immutable previous
    // substep on both sides, writing exclusively to this object's next state.
    [loop] for(uint j=0;j<maxBodies;++j) {
        if(j==id)continue;
        Body b=before[j];
        if(!b.bits)continue;
        float3 delta=a.p-b.p;
        float dist2=dot(delta,delta);
        if(dist2>4.f || dist2<1.e-8f)continue;
        float rb=.53f*length(b.extent),ra=.53f*radius;
        if(dist2>=(ra+rb)*(ra+rb))continue;
        float3 n=delta*rsqrt(dist2);
        resolve(a,-n*ra,n,ra+rb-sqrt(dist2),b.velocity+cross(b.omega,n*rb),b.invMass);
        InterlockedAdd(meter[3],1u);
    }
    if(touched) {
        a.omega*=.9f;
        if(dot(a.velocity,a.velocity)<.12f && dot(a.omega,a.omega)<1.f) {
            a.omega=0.f; a.velocity=0.f;
        }
    }
    a.omega*=min(.999f,16.f*rsqrt(max(.001f,dot(a.omega,a.omega))));
    a.velocity*=min(.999f,21.f*rsqrt(max(.001f,dot(a.velocity,a.velocity))));
    if(!all(isfinite(a.p))||!all(isfinite(a.rotation))) {
        a=(Body)0; InterlockedAdd(meter[4],1u);
    }
    bodies[id]=a;
}

[numthreads(1,1,1)]
void ClearDraw(uint id:SV_DispatchThreadID) {
    args.Store4(0,uint4(indexCount,0,0,0));args.Store(16,0u);
    meter[0]=0u;meter[5]=0u;
}

[numthreads(32,1,1)]
void Emit(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    uint id=group.x;
    if(id>=maxBodies || lane>=27u)return;
    Body a=before[id];
    if(!a.bits || !(a.bits&(1u<<lane)))return;
    uint outId;args.InterlockedAdd(4,1u,outId);
    float decay=saturate((a.life-a.age)*2.f);
    float3 pos=a.p+rotateQ(a.rotation,(gridPoint(lane)-a.com)*a.pitch);
    float3 s=max(.001f,a.pitch*decay*.993f);
    float3 x=rotateQ(a.rotation,float3(1,0,0)),y=rotateQ(a.rotation,float3(0,1,0)),z=cross(x,y);
    Instance o=(Instance)0;
    o.x=float4(x*s.x,0);o.y=float4(y*s.y,0);o.z=float4(z*s.z,0);
    o.origin=float4(pos+origin,1);o.normalW=float4(0,0,0,1);
    o.normalX=float4(x/s.x,0);o.normalY=float4(y/s.y,0);o.normalZ=float4(z/s.z,0);
    o.color=float4(a.shade*float3(.48,.41,.35),1);
    o.material=float4(0,.91,1,float(blockMaterial));
    o.uv=float4(.7,.7,0,0);o.uvClamp=float4(0,0,1,1);
    instances[outId]=o;
    InterlockedAdd(meter[0],1u);
    if(lane==firstbitlow(a.bits))InterlockedAdd(meter[5],1u);
}

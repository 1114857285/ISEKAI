// AI_NAV_FRACTURE_ASSEMBLY. Standing and released material share the same
// atlas. A cut labels contacts between cells. It never erases a sphere.
#include "fracture_stone.hlsli"
#include "fracture_units.hlsli"
#include "fracture_material.hlsli"
struct Tile {
    float3 lo; uint base;
    float3 pitch; uint cluster;
    float3 hi; uint level;
    uint3 n; uint count;
    uint foot,mask,source,structure;
};
struct Pose { float4 q; float3 offset; uint id; };
struct Chip {
    float4 q;
    float3 pos; uint cell;
    float3 v; uint tile;
    float3 spin; float still;
};
cbuffer SkinCommand : register(b0) {
    uint total, nTiles, nBlocks, nFaces;
    uint bondCount, limit, indexCount, rev;
    float3 contact; float reach;
    float3 direction; float dt;
    float3 lower; float pitch;
    uint2 dim; uint stone,mode;
    float3 eye; float cone;
    float3 look; uint count;
};
StructuredBuffer<Tile> tiles:register(t0);
StructuredBuffer<uint> cellTiles:register(t1);
StructuredBuffer<Finish> finishes:register(t2);
StructuredBuffer<Facing> facings:register(t3);
StructuredBuffer<uint> grid:register(t4);
StructuredBuffer<float> terrain:register(t5);
StructuredBuffer<uint4> bonds:register(t6);
StructuredBuffer<Pose> pose:register(t7);
globallycoherent RWStructuredBuffer<uint4> nodes:register(u0);
RWStructuredBuffer<uint> section:register(u1);
RWStructuredBuffer<uint> owners:register(u2);
RWStructuredBuffer<Chip> chips:register(u3);
RWStructuredBuffer<uint> report:register(u4);
RWStructuredBuffer<Instance> instances:register(u5);
RWByteAddressBuffer args:register(u6);
RWStructuredBuffer<uint> events:register(u7);
static const uint absent=0xffffffffu, chipBit=0x80000000u;
static const uint buckets=65536u;
uint fold(uint k){k^=k>>16;k*=0x7feb352du;k^=k>>15;k*=0x846ca68bu;return k^(k>>16);}
float noise01(uint k){return (fold(k)&65535u)/65535.f;}
float3 unitOr(float3 p,float3 alt) {return dot(p,p)>1.e-7f?p*rsqrt(max(1.e-7f,dot(p,p))):alt;}
float3 rotate(float4 q,float3 p){return p+2.f*cross(q.xyz,cross(q.xyz,p)+q.w*p);}
float ground(float2 p);
uint mediumBase(){return max(65536u,16u*(nTiles+1u));}
uint structureBox(uint s){return dim.x*dim.y+1u+6u*s;}
float baseHeight(Tile t){return asfloat(grid[structureBox(t.structure)+1u]);}
uint at(Tile t,uint3 p){return t.base+p.x+t.n.x*(p.z+p.y*t.n.z);}
bool locateCell(uint id,out Tile t,out uint i,out uint3 p) {
    i=min(id,total-1u);
    t=tiles[cellTiles[i]];
    uint local=i-t.base;
    p=uint3(local%t.n.x,local/(t.n.x*t.n.z),(local/t.n.x)%t.n.z);
    return id<total;
}

bool locate(uint3 g,uint lane,out Tile t,out uint i,out uint3 p) {
    return locateCell((g.x+65535u*g.y)*128u+lane,t,i,p);
}
bool singleSite(){return (mode&(32u|128u))!=0u;}
bool editCell(uint3 g,uint lane,out Tile t,out uint i,out uint3 p){
    // Interleaved sites may share the same enclosing interval. Ignore every
    // other site's cells, including padding lanes in the last group.
    bool local=singleSite();
    uint id=(g.x+65535u*g.y)*128u+lane+(local?nFaces:0u);
    bool ok=locateCell(id,t,i,p);
    return ok&&(!local||(id<nBlocks&&t.structure==(mode>>8u)));
}

// During mechanical contact eye/ look/ cone hold the swept core centre,
// half extents and shoulder overhang. Match Matter::CrushContact, including
// cells clipped by a face when their centres are outside the volume.
bool sweptOverlap(float3 lo,float3 hi){
    if(any(hi<=eye-look-float3(cone,0,cone))||any(lo>=eye+look+float3(cone,0,cone)))return false;
    return all(hi.xz>eye.xz-look.xz)&&all(lo.xz<eye.xz+look.xz) ||
        (hi.y>eye.y+.20f*look.y && lo.y<eye.y+.64f*look.y);
}
// The affected cross section is measured against its own surviving support
// polygon and the centre of the load above it. Separate buildings, even when
// touching, cannot donate foundation area to one another.
[numthreads(128,1,1)]
void ClearSection(uint i:SV_DispatchThreadID) {
    if(i<8)events[i]=(i==5)?rev:0u;
    if(singleSite()){
        if(i!=0u)return;
        i=mode>>8u;
    }
    if(i<=nTiles){
        [unroll]for(uint k=0;k<15;++k)section[i*16+k]=0;
        // Cull entire standing structures only. A selected moving body
        // may be arbitrarily far from its source, so keep that path full.
        // Ground settlement is a horizontal square, not a 3D sphere.
        uint b=structureBox(i);
        float3 lo=asfloat(uint3(grid[b],grid[b+1u],grid[b+2u]));
        float3 hi=asfloat(uint3(grid[b+3u],grid[b+4u],grid[b+5u]));
        float3 d=max(max(lo-contact,contact-hi),0.f);
        bool nearField=(mode&8u)?all(d.xz<=reach+pitch+.01f):all(d<=reach+3.01f);
        if(mode&16u)nearField=sweptOverlap(lo,hi);
        // Contact uses the receiving tile's site. Keep its entire bond graph.
        if(mode&128u)nearField=i==(mode>>8u);
        if(mode&32u){
            uint selected=i==(mode>>8u)?1u:0u;
            section[i*16+12u]=selected;
            section[i*16+15u]=selected;
        }else if(mode&64u){
            // Use the original contacting area of the actual footing that
            // was lost. Unrelated spans inside the dirty rect stay asleep.
            uint reference=0u;
            if(i<(mode>>8u))reference=section[mediumBase()+i];
            section[i*16u+15u]=reference?1u:0u;
            // A stem that broke (Impact::stems): it parts at that height,
            // whatever it stands on.
            [branch]if(reference&0x80000000u){
                section[i*16u+11u]=1u;section[i*16u+12u]=2u;
                section[i*16u+13u]=asuint((reference&0x7fffffffu)*.001f);
            }else section[i*16u+3u]=reference?reference-1u:0u;
        }else section[i*16+15u]=(count!=0u||nearField)?1u:0u;
    }
}
// AI_NAV_CROWN_PRESSURE. Rebuild the local transmission field on demand.
// The middle of the volume is the actual point of contact, not the end
// of an arbitrary tunnel behind the surface. No persistent pressure grid.

uint sphericalBase(uint seq){return mediumBase()+262144u*(1u+(seq&1u));}
uint waveIndex(float3 metric){
    uint3 k=(uint3)clamp(floor(metric*(32.f/reach)+32.f),0.f,63.f);
    return k.x+64u*k.y+4096u*k.z;
}
float3 sampleDir(uint i){
    return ((float3)((i>>uint3(0,6,12))&63u)-31.5f)*(reach/32.f);
}
[numthreads(128,1,1)]
void Impedance(uint i:SV_DispatchThreadID){
    if(i>=262144u)return;
    float3 p=contact+sampleDir(i);
    int2 q=(int2)floor((p.xz-lower.xz)/pitch);
    uint stop=(p.y<ground(p.xz))?440u:0u;
    if(all(q>=0)&&all(q<(int2)dim)){
        uint bin=q.x+dim.x*q.y;
        uint end=grid[bin+1u];
        [loop]for(uint j=grid[bin];j<end;++j){
            const uint tile=grid[j];
            Tile t=tiles[tile];
            if(any(p<t.lo)||any(p>=t.hi))continue;
            uint3 k=min((uint3)floor((p-t.lo)/t.pitch),t.n-1u);
            if(owners[at(t,k)]==0u)stop=max(stop,(uint)round(256.f*finishes[tile].density));
        }
    }
    section[mediumBase()+i]=stop;
}
[numthreads(128,1,1)]
void Rubble(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!locate(g,lane,t,i,p))return;
    uint a=owners[i];
    if(!a||(a&chipBit)!=0u)return;
    Pose f=pose[a];
    float3 d=rotate(f.q,t.lo+((float3)p+.5f)*t.pitch)+f.offset-contact;
    float r=.5f*length(t.pitch);
    if(any(abs(d)>reach+r))return;
    int3 lo=(int3)clamp(floor((d-r)*(32.f/reach)+32.f),0.f,63.f);
    int3 hi=(int3)clamp(floor((d+r)*(32.f/reach)+32.f),0.f,63.f);
    uint strength=(uint)round(256.f*finishes[t.source].density);
    [loop]for(int z=lo.z;z<=hi.z;++z)
    [loop]for(int y=lo.y;y<=hi.y;++y)
    [loop]for(int x=lo.x;x<=hi.x;++x){
        uint bin=x+64u*y+4096u*z;
        float3 r0=rotate(float4(-f.q.xyz,f.q.w),sampleDir(bin)-d);
        if(all(abs(r0)<=t.pitch*.5f))InterlockedMax(section[mediumBase()+bin],strength);
    }
}
[numthreads(128,1,1)]
void Exposure(uint i:SV_DispatchThreadID){
    if(i>=262144u)return;
    const float3 d=sampleDir(i);
    const float distance=length(d);
    float attenuation=0;
    if(distance<reach){
        // Integrate resistance only along the path to the sample. Air
        // in a new breach carries the wave past a previously solid wall.
        uint n=max(1u,(uint)ceil(distance*32.f/reach));
        // A ray grazing a facade must not travel its whole length
        // through the stone. A second, slightly longer path follows the
        // outer air layer, then enters the material near the receiver.
        // Both paths pay for every solid they encounter, including debris.
        const float3 bow=direction*min(.125f*reach,.38f*distance);
        float3 prior=0.f;
        float h=distance/n,load=0,skin=0,travelled=0;
        [loop]for(uint j=0;j<n;++j){
            uint index=waveIndex(d*((j+.5f)/n));
            load+=section[mediumBase()+index]*h*(1.f/(256.f*2.42f));
            float u=(j+1.f)/n;
            float3 end=d*u+bow*(4.f*u*(1.f-u));
            float ds=length(end-prior);
            skin+=section[mediumBase()+waveIndex(.5f*(end+prior))]*ds*(1.f/(256.f*2.42f));
            travelled+=ds;
            prior=end;
        }
        // Dimensionless attenuation in our fictional pressure field.
        // Directly exposed and transmitted stress are distinct.
        float resistance=min(load,skin+.86f*max(0.f,travelled-distance))*(26.f/max(6.f,reach));
        attenuation=rcp(1.f+.046f*resistance+.0046f*resistance*resistance);
    }
    section[sphericalBase(rev)+i]=asuint(attenuation);
}
float radialPressure(float3 d,uint seq){
    float r2=dot(d,d)/(reach*reach);
    float w=saturate(1.f-r2);
    return asfloat(section[sphericalBase(seq)+waveIndex(d)])*w*w/(1.f+2.f*r2);
}
uint patch(Tile t,float3 p,float3 w,float power,uint id,uint owner) {
    float3 d=w-contact;
    bool wave=(mode&1u)!=0u;
    bool collision=(mode&2u)!=0u;
    float axial=dot(direction,d);
    float3 lateral=d-axial*direction;
    // The impulse footprint and the local rupture are different things.
    // A shallow hit cannot dissolve an entire upper storey on contact.
    float r=wave?.63f*power:collision?power*.64f+.4f:.322f*power+.71f;
    float depth=wave?.32f*power:collision?power*.78f+.65f:.76f*power+1.05f;
    float dz=wave?axial/depth:(axial-depth*.43f)/(depth*.63f+.65f);
    float d2=dot(lateral,lateral)/(r*r)+dz*dz;
    float3 u=p*.61f+float3(1,3,5)*(t.structure*.157f);
    float joint=.089f*sin(dot(u,float3(.92f,.77f,-.61f)))+.067f*cos(dot(u,float3(.38f,1.63f,.83f)));
    float toughness=finishes[t.source].stone>.5f?1.f:.94f;
    bool inside=(mode&16u)!=0u||d2<=toughness+joint;
    bool radial=(mode&4u)!=0u;
    if(finishes[t.source].stone<-.5f&&finishes[t.source].stone>-2.5f){
        // A broad crown loads a long lever. Keep the trunk and branches
        // together on an overturn. Split only near the highly loaded section.
        float3 span=t.hi-t.lo;
        float slender=saturate(9.f*max(span.x,span.z)/max(.1f,span.y));
        float threshold=lerp(.005f,.022f,slender*slender);
        float field=(mode&16u)?1.f:radial?radialPressure(d,rev):(inside?saturate(1.f-.75f*d2):0);
        if(field<threshold)return 0u;
        if(field<.185f)return 0x40000000u+t.structure;
        uint split=(field>.56f&&p.y>(t.lo.y+t.hi.y)*.5f)?1u:0u;
        return 0x41000000u+2u*t.source+split;
    }
    if(radial){
        float resistance=clamp(finishes[t.source].density/2.42f,.52f,1.34f);
        float field=radialPressure(d,rev);
        inside=field>(.158f+.088f*resistance+.16f*joint);
    }
    bool rock=finishes[t.source].stone>1.5f;
    uint code=0;
    if(rock){
        // A folded bedding family and a second, intersecting joint set.
        // These planes are persistent across strikes and rotate with the
        // detached rock. The stronger bridges between them can still fail.
        float3 bed=float3(dot(p,float3(.034,.014,-.021)),dot(p,float3(0,-.015,.027))+.009f*p.x,
            dot(p,float3(-.011,.051,.005))+.18f*sin(.056f*p.x+.022f*p.z));
        float3 dist=abs(frac(bed+.5f)-.5f);
        float seam=1.f-smoothstep(.015f,.19f,min(dist.x,min(dist.y,dist.z)));
        if(radial)inside=radialPressure(d,rev)>.358f-.164f*seam+.13f*joint;
        int3 band=(int3)floor(bed);
        code=fold(asuint(band.x)^fold(asuint(band.y)+35u)^fold(asuint(band.z)+271u));
    }
    // Anisotropic cells in the impact frame. A thin wall is fractured
    // through its thickness, including a strike on an already rotating wall.
    float3 aim=direction,midpoint=contact;
    if(owner!=0u){
        Pose f=pose[owner];
        float4 inv=float4(-f.q.xyz,f.q.w);
        aim=rotate(inv,aim);
        midpoint=rotate(inv,contact-f.offset);
    }
    float3 samplePoint=p;
    float3 size=t.hi-t.lo,centre=(t.hi+t.lo)*.5f;
    if(radial)aim=size.x<min(size.y,size.z)?float3(1,0,0):size.z<size.y?float3(0,0,1):float3(0,1,0);
    if(size.x<min(size.z,size.y)*.51f&&size.x<3.4f)samplePoint.x=centre.x;
    if(size.y<min(size.x,size.z)*.51f&&size.y<3.4f)samplePoint.y=centre.y;
    if(size.z<min(size.x,size.y)*.51f&&size.z<3.4f)samplePoint.z=centre.z;
    const float3 across=unitOr(cross(aim,abs(aim.y)<.92f?float3(0,1,0):float3(0,0,1)),float3(1,0,0));
    const float3 lift=cross(across,aim);
    float3 h=samplePoint-midpoint;
    float3 x=float3(dot(h,across),dot(h,lift),dot(h,aim));
    float width=clamp(2.65f+.105f*power,2.8f,6.4f);
    float3 q=float3(x.x+.34f*x.y,x.y-.24f*x.x+.21f*x.z,x.z-.16f*x.y)/(width*float3(.86f,1.14f,.95f));
    q*=1.f+.92f/(1.f+1.5f*length(q));
    float best=1.e8f;
    [loop]for(uint index=0;index<(inside&&!rock?27u:0u);index++){
        int3 cell=(int3)floor(q)+int3(index%3u,(index/3u)%3u,index/9u)-1;
        uint candidate=fold(asuint(cell.x)^fold(asuint(cell.y)+49u)^fold(asuint(cell.z)*31u+t.structure));
        float3 seed=(float3)cell+.09f+.82f*float3(noise01(candidate),noise01(candidate+1),noise01(candidate+5));
        float3 delta=seed-q;
        float metric=dot(delta,delta);
        if(metric<best){code=candidate;best=metric;}
    }
    // Comminution at the contact itself is local and accounts for its own
    // mass. This creates space for the surrounding cracked plates to slide.
    const float core=min(.093f*power+.46f,6.5f);
    const bool crushed=!rock&&dot(d,d)<core*core;
    return inside?(crushed?0x60000000u+id:2u+(code&0x3fffffffu)):0u;
}
[numthreads(128,1,1)]
void Measure(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!editCell(g,lane,t,i,p))return;
    nodes[i]=uint4(absent,0,0,0);
    if(!section[t.structure*16u+15u])return;
    uint owner=owners[i];
    if(owner!=0u&&owner!=count)return;
    if((mode&136u)==136u){
        // AI_NAV_FRACTURE_SLICE: a clean cut. Nothing is broken; the two sides
        // are welded each for itself, and the upper has nothing under it.
        if(owner!=0u)return;
        float3 q=t.lo+((float3)p+.5f)*t.pitch-contact;
        bool above=dot(q,direction)>0;
        [branch]if(cone>0){
            // AI_NAV_FRACTURE_HOLE: what is inside goes, and holds nothing.
            float along=dot(q,look);
            q-=look*along;
            bool inside=dot(q,q)<cone*cone&&(dot(look,look)<.5f||(along>0&&along<eye.x));
            nodes[i]=uint4(i,inside?0x60000000u:0u,0,0);
            if(inside)InterlockedAdd(events[1],1u);
            // A blade with an end reaches that far about the contact.
        }else nodes[i]=uint4(i,above&&(eye.x<=0||dot(q,q)<eye.x*eye.x)?1u:0u,0,0);
        return;
    }
    if(mode&32u){
        // Only the footing failed. Weld the intact cells along real bonds.
        // No direct fragments, fracture patterns, or outward explosion.
        if(owner==0u)nodes[i]=uint4(i,1u,0,0);
        return;
    }
    float power=owner==0u&&count!=0u?reach*dt:reach;
    if(power<=.01f)return;
    float3 a=t.lo+(float3)p*t.pitch;
    float3 mid=a+.5f*t.pitch;
    float3 w=mid;
    if(owner!=0u){
        Pose f=pose[count];w=rotate(f.q,mid)+f.offset;
    }
    uint fracture=0;
    float3 delta=w-contact;
    bool settling=(mode&8u)!=0u;
    const bool selected=(mode&16u)?(owner==0u&&finishes[t.source].stone<=1.5f&&sweptOverlap(a,a+t.pitch)):
        dot(delta,delta)<(power+3.f)*(power+3.f);
    [branch]if(!settling&&selected)
        fracture=patch(t,mid,w,power,i,owner);
    // A fast moving bank can push up over roots without excavating them.
    if(settling&&owner==0u&&finishes[t.source].stone<-.5f&&finishes[t.source].stone>-2.5f&&all(abs(delta.xz)<=power+pitch)
       &&ground(mid.xz)>max(t.lo.y,baseHeight(t))+max(.7f,1.8f*t.pitch.x))
        fracture=0x40000000u+t.structure;
    nodes[i]=uint4(i,fracture,0,0);
    if(fracture!=0u){
        InterlockedAdd(events[1],1u);
        if(owner!=0u)InterlockedAdd(events[7],1u);
        InterlockedOr(section[t.structure*16u+12u],1u);
    }
    if(owner!=0u)return;
    uint b=t.structure*16u;
    // Fixed point accumulation in local metres. Long, low curtains have
    // their own continuous foundation. Only standing material is counted.
    float foundation=baseHeight(t);
    float h=settling?foundation+.04f:max(foundation+.04f,contact.y);
    float2 xz=clamp(mid.xz-contact.xz,-350.f,350.f);
    if(mid.y>h&&fracture==0u){
        // Units of 1/8 m³ of reference stone. Upper roof panels and dense
        // footings contribute different moments to the remaining supports.
        uint load=max(1u,(uint)round(t.pitch.x*t.pitch.z*t.pitch.y*finishes[t.source].density/2.42f));
        InterlockedAdd(section[b+0],load);
        InterlockedAdd(section[b+1],asuint((int)round(xz.x*load*8)));
        InterlockedAdd(section[b+2],asuint((int)round(xz.y*load*8)));
    }
    if(h<a.y||h>=a.y+t.pitch.y)return;
    uint area=max(1u,(uint)round(64.f*t.pitch.x*t.pitch.z));
    if(!(mode&64u))InterlockedAdd(section[b+3],area);
    if(fracture!=0u)return;
    if(settling&&a.y>ground(mid.xz)+.09f){
        if(all(abs(delta.xz)<=power+pitch))InterlockedOr(section[b+12],1u);
        return;
    }
    InterlockedAdd(section[b+4],area);
    InterlockedAdd(section[b+5],asuint((int)round(xz.x*area*8)));
    InterlockedAdd(section[b+6],asuint((int)round(xz.y*area*8)));
    InterlockedMax(section[b+7],(uint)round((384.f-xz.x+t.pitch.x*.5f)*32));
    InterlockedMax(section[b+8],(uint)round((384.f+xz.x+t.pitch.x*.5f)*32));
    InterlockedMax(section[b+9],(uint)round((384.f-xz.y+t.pitch.z*.5f)*32));
    InterlockedMax(section[b+10],(uint)round((384.f+xz.y+t.pitch.z*.5f)*32));
}
[numthreads(128,1,1)]
void Stress(uint s:SV_DispatchThreadID){
    if(singleSite()){
        if(s!=0u)return;
        s=mode>>8u;
    }
    if(s>nTiles)return;
    uint b=s*16u;
    float area=section[b+3],left=section[b+4],load=section[b];
    if(!section[b+12]||area<=left||load<=0.f)return;
    float2 centre=float2(asint(section[b+1]),asint(section[b+2]))/(8.f*load);
    float2 bearing=float2(asint(section[b+5]),asint(section[b+6]))/(8.f*max(left,1.f));
    float2 lo=384.f-float2(section[b+7],section[b+9])/32.f;
    float2 hi=float2(section[b+8],section[b+10])/32.f-384.f;
    float2 relative=abs(centre-bearing)/max(.5f,(hi-lo)*.5f);
    float eccentric=max(relative.x,relative.y);
    float ratio=left/area;
    // This is a game material envelope, not a code value for real masonry.
    // As the centre of loading leaves the compressed section, a residual
    // narrow strip can become a pivot rather than an infinitely stiff glue.
    float slender=load*64.f/(area*sqrt(area/64.f));
    float demand=(1.f-ratio)*(.49f+.075f*min(5.f,slender)+.66f*eccentric);
    // This selects the region that needs a dynamic load path. It is not
    // a fracture decree. The joint reactions decide what actually opens.
    if(!left||any(centre<lo)||any(centre>hi)||demand>ratio){
        section[b+11]=1u;
        float2 lever=centre-bearing;
        float2 slope=lever/max(length(lever),.25f);
        float2 transverse=(mode&4u)?float2(slope.y,-slope.x):float2(direction.z,-direction.x);
        slope=.23f*slope+.13f*transverse;
        section[b+13]=asuint(slope.x);
        section[b+14]=asuint(slope.y);
        InterlockedAdd(events[6],1u);
    }
}
[numthreads(128,1,1)]
void Seam(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!editCell(g,lane,t,i,p))return;
    if((mode&136u)==136u)return;
    if(!section[t.structure*16u+12u]){nodes[i].x=absent;return;}
    if(owners[i]!=0u){if(!events[7])nodes[i].x=absent;return;}
    if(nodes[i].x==absent||nodes[i].y!=0u)return;
    uint b=t.structure*16u;
    if(section[b+11]){
        float3 rest=t.lo+((float3)p+.5f)*t.pitch;
        float2 slope=asfloat(uint2(section[b+13],section[b+14]));
        float2 delta=rest.xz-contact.xz;
        float foot=baseHeight(t);
        if((mode&64u)&&(section[b+12]&2u))foot+=asfloat(section[b+13]);
        float depth=rest.y-((mode&8u)?foot:max(foot+.04f,contact.y+clamp(dot(delta,slope),-4.f,4.f)));
        if(depth>0.f){
            // Local masonry wings bound the wound. Larger, distant parts
            // stay intact. The wings are attached at their actual contacts.
            float2 span=(mode&4u)?slope*3.4f:float2(direction.z,-direction.x);
            float lever=dot(delta,span);
            float knee=.24f*reach+1.1f+clamp(.31f*lever,-3.f,3.f);
            uint side=lever>.48f*depth?1u:0u;
            nodes[i].y=(mode&8u)?1u:depth<knee?0x50000000u+2u*t.source+side:1u;
        }
    }
}
uint rootOf(uint x){
    [loop]for(uint k=0;k<4096u;++k){
        if(x>=total)return absent;
        uint a=nodes[min(x,total-1)].x;
        if(a>=x)return a;
        x=a;
    }
    InterlockedOr(events[3],1u);return absent;
}
void joinCells(uint a,uint b) {
    if(max(a,b)>=total)return;
    if(nodes[a].y!=nodes[b].y||owners[a]!=owners[b])return;
    [allow_uav_condition]for(uint k=0;k<256u;++k){
        a=rootOf(a);b=rootOf(b);
        if(a==b||max(a,b)>=total)return;
        uint hi=max(a,b),lo=min(a,b),was;
        InterlockedCompareExchange(nodes[hi].x,hi,lo,was);
        if(was==hi)return;
        a=lo;b=was;
    }
    InterlockedOr(events[3],2u);
}
[numthreads(128,1,1)]
void Weld(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!editCell(g,lane,t,i,p))return;
    if((!events[1]&&!(mode&8u))||nodes[i].x==absent)return;
    if(p.x)joinCells(i,i-1u);
    if(p.z)joinCells(i,i-t.n.x);
    if(p.y)joinCells(i,i-t.n.x*t.n.z);
}
[numthreads(128,1,1)]
void Joint(uint i:SV_DispatchThreadID){
    if(singleSite())i+=indexCount;
    if(i>=bondCount)return;
    if(!events[1]&&!(mode&8u))return;
    uint2 b=bonds[i].xy;
    if(singleSite()&&tiles[cellTiles[b.x]].structure!=(mode>>8u))return;
    joinCells(b.x,b.y);
}
[numthreads(128,1,1)]
void Bearing(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!editCell(g,lane,t,i,p))return;
    if((!events[1]&&!(mode&8u))||nodes[i].x==absent)return;
    uint r=rootOf(i);
    if(r>=total){InterlockedOr(events[3],4u);return;}
    nodes[i].x=r;
    if(owners[i]==0u&&nodes[i].y==0u&&t.lo.y+p.y*t.pitch.y<=ground(t.lo.xz+((float2)p.xz+.5f)*t.pitch.xz)+.09f)
        InterlockedOr(nodes[r].z,1u);
}
[numthreads(128,1,1)]
void Publish(uint3 g:SV_GroupID,uint lane:SV_GroupIndex) {
    Tile t;uint i;uint3 p;
    if(!editCell(g,lane,t,i,p))return;
    if(!events[1]&&!(mode&8u))return;
    uint r=nodes[i].x;
    if(r>=total)return;
    if(nodes[min(r,total-1u)].z!=0u)return;
    bool released=nodes[i].y<2u||(nodes[i].y>>28u)==5u;
    if(released)InterlockedAdd(events[2],1u);
    if(i==r)InterlockedAdd(events[4],1u);
    uint slot;
    InterlockedAdd(events[0],1u,slot);
    if(slot>=total){InterlockedOr(events[3],8u);return;}
    events[8u+2u*slot]=i|(released?chipBit:0u);
    events[9u+2u*slot]=r;
}

// Secondary materials. Only a separated one- or two-cell remnant can reach
// this pass. Hash snapshots keep pair impulses independent of write order.
// The hash and the label workspace have disjoint dispatch lifetimes.
float ground(float2 p) {
    float2 a=clamp((p-lower.xz)/pitch,0.f,(float2)(dim-1));
    uint2 i=min((uint2)a,dim-2);
    float2 f=a-i;
    uint z=i.x+dim.x*i.y;
    float m=terrain[z],b=terrain[z+1],c=terrain[z+dim.x],d=terrain[z+dim.x+1];
    return lower.y+m+(f.y>=f.x?(d-c)*f.x+(c-m)*f.y:(b-m)*f.x+(d-b)*f.y);
}
uint bucket(int3 c){return fold(asuint(c.x)*73856093u^asuint(c.z)*19349663u^asuint(c.y)*83492791u)&(buckets-1u);}
[numthreads(128,1,1)]
void ClearBins(uint i:SV_DispatchThreadID) {
    if(i<buckets)section[i]=absent;
}
[numthreads(128,1,1)]
void Scatter(uint i:SV_DispatchThreadID) {
    if(i>=count)return;
    Chip a=chips[i];
    float3 span=tiles[a.tile].pitch;
    float radius=clamp((i%3u==0u?.42f:.34f)*pow(abs(span.x*span.y*span.z),.333333f),.12f,.775f);
    float mass=span.x*span.y*span.z*finishes[a.tile].density;
    uint prior;
    InterlockedExchange(section[bucket((int3)floor(a.pos/1.56f))],i,prior);
    nodes[i]=uint4(asuint(a.pos),prior);
    nodes[total+i]=uint4(asuint(a.still<0?float3(0,0,0):a.v),f32tof16(radius)|(f32tof16(mass)<<16));
}
// Point contact against remaining masonry, not an intact bounding proxy.
void chipWall(inout Chip a,float radius) {
    int2 q=(int2)floor((a.pos.xz-lower.xz)/pitch);
    if(any(q<0)||any(q>=(int2)dim))return;
    uint bin=q.x+dim.x*q.y;
    uint end=grid[bin+1];
    [loop]for(uint j=grid[bin];j<end;++j){
        Tile t=tiles[grid[j]];
        if(any(a.pos<t.lo)||any(a.pos>=t.hi))continue;
        uint3 k=min((uint3)floor((a.pos-t.lo)/t.pitch),t.n-1u);
        if(owners[at(t,k)]!=0u)continue;
        float3 v=t.lo+(.5f+(float3)k)*t.pitch;
        float3 d=a.pos-v;
        float3 overlap=t.pitch*.5f-abs(d);
        float3 n=overlap.x<min(overlap.y,overlap.z)?float3(1,0,0):overlap.y<overlap.z?float3(0,1,0):float3(0,0,1);
        n*=dot(d,n)>=0.f?1.f:-1.f;
        a.pos+=n*(.2f*radius+dot(abs(n),overlap));
        a.v-=1.035f*min(0.f,dot(n,a.v))*n;
        a.v*=.71f;a.spin*=.54f;
        break;
    }
}
[numthreads(128,1,1)]
void Integrate(uint i:SV_DispatchThreadID){
    if(i>=count)return;
    Chip a=chips[i];
    if(a.still<0.f){
        a.still=min(0.f,a.still+dt);
        chips[i]=a;
        return;
    }
    // Only old material can be struck again. Birth velocity is already in
    // the reference frame of its parent, including angular velocity.
    if(i<(mode&0x3fffffffu)){
        float3 d=a.pos-contact;
        float p=(mode&0x80000000u)?sqrt(radialPressure(d,(mode>>30u)&1u)):saturate(1.f-length(d)/reach);
        if(p>0.f){
            float3 s=tiles[a.tile].pitch;
            float mass=finishes[a.tile].density*s.x*s.y*s.z;
            float area=pow(abs(s.x*s.y*s.z),.666667f);
            float j=(.54f*reach)*area*p*p;
            a.v+=unitOr(d+float3(0,.3f,0),direction)*(j/max(.01f,mass));
            a.still=0.f;
        }
    }
    uint metrics=nodes[total+i].w;
    float radius=f16tof32(metrics&65535u),massHere=max(.001f,f16tof32(metrics>>16));
    int3 cell=(int3)floor(a.pos/1.56f);
    float3 move=0,impulse=0;
    float neighbours=0;
    bool bearing=false;
    [loop]for(int x=-1;x<=1;++x)
    [loop]for(int y=-1;y<=1;++y)
    [loop]for(int z=-1;z<=1;++z){
        uint j=section[bucket(cell+int3(x,y,z))];
        [loop]for(uint hop=0u;hop<96u;++hop){
            if(j>=count)break;
            uint other=min(j,count-1u);
            uint4 b=nodes[other];
            j=b.w;
            if(other==i)continue;
            float3 d=a.pos-asfloat(b.xyz);
            float d2=dot(d,d);
            if(d2<1.e-8f||d2>2.45f)continue;
            uint4 link=nodes[total+other];
            float penetration=radius+f16tof32(link.w&65535u)-sqrt(d2);
            if(penetration<=0)continue;
            float3 n=d*rsqrt(d2);
            float massThere=f16tof32(link.w>>16);
            float weight=massThere/(massThere+massHere);
            float3 rel=a.v-asfloat(link.xyz);
            float closing=min(dot(rel,n),0.f);
            impulse-=weight*(1.015f*closing*n+.21f*(rel-dot(rel,n)*n));
            move+=n*penetration*weight;
            bearing=bearing||n.y>.45f;
            neighbours+=1;
        }
    }
    float inv=1.f/max(1.f,neighbours*.64f);
    if(a.still>.44f&&dot(impulse,impulse)<.52f&&dot(move,move)<.008f)return;
    a.v+=impulse*inv;
    a.pos+=move*(.54f*inv);
    a.pos+=a.v*dt;
    a.pos.y-=.5f*standardGravity*dt*dt;
    a.v.y-=standardGravity*dt;
    float4 q=a.q;
    q+=float4(a.spin*q.w+cross(a.spin,q.xyz),-dot(a.spin,q.xyz))*(.5f*dt);
    a.q=normalize(q);
    chipWall(a,radius);
    float3 down=rotate(float4(-a.q.xyz,a.q.w),float3(0,-1,0))*tiles[a.tile].pitch;
    float h=0;
    float3 lowest=0;
    [unroll]for(uint vertex=0;vertex<12;++vertex){
        float3 v=rockVertices[(i%3u)*12u+vertex];
        float projection=dot(v,down);
        if(projection>h){h=projection;lowest=v;}
    }
    float floorY=ground(a.pos.xz)+h;
    if(a.pos.y<floorY){
        a.pos.y=floorY;
        // Inelastic contact at the low vertex. An off-centre landing can
        // turn a flake, but its centre cannot bounce like a rubber ball.
        float3 arm=rotate(a.q,lowest*tiles[a.tile].pitch);
        float inertia=max(.005f,massHere*radius*radius*.55f);
        float speed=-(a.v+cross(a.spin,arm)).y;
        float j=max(0.f,speed)/(1.f/massHere+dot(arm.xz,arm.xz)/inertia);
        float friction=.73f*max(j,-a.v.y*massHere);
        a.v.xz*=saturate(1.f-friction/max(.0001f,massHere*length(a.v.xz)));
        a.v.y=min(max(0.f,-a.v.y*.018f),max(0.f,a.v.y+j/massHere));
        a.spin+=cross(arm,float3(0,j,0))/inertia;
        a.spin*=speed>3.f?.39f:.83f;
        bearing=true;
    }
    if(bearing){
        a.v*=.94f;a.spin*=.93f;
    }
    if(bearing&&dot(a.v,a.v)<.14f&&dot(a.spin,a.spin)<.38f){
        a.still+=dt;
        if(a.still>.44f){a.v=0;a.spin=0;}
    }else a.still=0;
    if(!all(isfinite(a.pos))||!all(isfinite(a.q))||!all(isfinite(a.v))||!all(isfinite(a.spin))){
        InterlockedAdd(report[5],1u);
        return;
    }
    chips[i]=a;
}
[numthreads(1,1,1)]
void Clear(uint i:SV_DispatchThreadID) {
    args.Store4(0,uint4(indexCount,0,0,0));args.Store(16,0u);
    [unroll]for(uint bin=1;bin<=3;++bin){
        args.Store4(20*bin,uint4((mode>>((bin-1)*8))&255u,0,0,0));args.Store(20*bin+16,0u);
    }
    report[0]=rev;report[1]=0;report[2]=0;report[3]=0;
    report[4]=count;report[6]=0;report[7]=0;report[8]=0;report[9]=0;
}
bool visible(float3 pos,float radius) {
    float3 d=pos-eye;
    return dot(d,look)+radius*1.25f+126.f>=length(d)*cone;
}
// AI_NAV_FRACTURE_SLICE. In place of the corners: the plane (its normal in twice 12
// bits, how far the middle of the cell is above it) and which corners go onto it.
static const uint sliceMark=33554431u;
// AI_NAV_FRACTURE_SLICE. The way out of the cut, in the axes of the box, and a
// direction across it by one angle: the axis of a hole.
float3 sliceWay(uint bits){
    float2 e=float2(bits&4095u,(bits>>12u)&4095u)*(2.f/4095.f)-1.f;
    float3 n=float3(e.x,1.f-abs(e.x)-abs(e.y),e.y);
    float t=saturate(-n.y);
    n.xz+=float2(n.x>=0?-t:t,n.z>=0?-t:t);
    return normalize(n);
}
void sliceFrame(float3 n,out float3 a,out float3 b){
    a=normalize(cross(n,abs(n.y)<.9f?float3(0,1,0):float3(1,0,0)));
    b=cross(n,a);
}
struct Blade {float4 a,b;}; // a plane (normal, offset; 0), or a hole (centre; axis or 0, radius)
Blade loadBlade(uint cut){
    uint from=total+2u*nTiles+8u*(cut-1u);
    Blade s;
    s.a=asfloat(uint4(owners[from],owners[from+1u],owners[from+2u],owners[from+3u]));
    s.b=asfloat(uint4(owners[from+4u],owners[from+5u],owners[from+6u],owners[from+7u]));
    return s;
}
// Which way is out of the cut, and how far p is.
float4 beyond(Blade s,float3 p){
    if(s.b.w<=0)return float4(s.a.xyz,dot(s.a.xyz,p)-s.a.w);
    float3 q=p-s.a.xyz;
    q-=s.b.xyz*dot(s.b.xyz,q);
    float l=max(.001f,length(q));
    return float4(q/l,l-s.b.w);
}
// Of the cuts through a tile (up to four, 7 bits each over the lowest bit) the
// one that is nearest to p.
Blade nearestBlade(uint marks,float3 p){
    marks>>=1u;
    Blade best=loadBlade(marks&127u);
    float d=abs(beyond(best,p).w);
    [loop]for(uint k=0;k<3u;++k){
        marks>>=7u;
        if(!marks)break;
        Blade s=loadBlade(marks&127u);
        float e=abs(beyond(s,p).w);
        if(e<d){d=e;best=s;}
    }
    return best;
}
// What the vertex shader needs to put corners of a box with these axes onto it.
uint4 sliceWords(Blade s,float3 c,float3 ax,float3 ay,float3 az,uint mask,uint pins){
    float4 f=beyond(s,c);
    float3 n=float3(dot(f.xyz,ax),dot(f.xyz,ay),dot(f.xyz,az));
    float3 m=n/max(.001f,abs(n.x)+abs(n.y)+abs(n.z));
    float2 e=m.y>=0?m.xz:(1.f-abs(m.zx))*float2(m.x>=0?1:-1,m.z>=0?1:-1);
    uint2 o=(uint2)round(saturate(e*.5f+.5f)*4095.f);
    uint bits=o.x|(o.y<<12u),bend=0,turn=0;
    [branch]if(s.b.w>0){
        bend=clamp((uint)round(log2(max(.26f,s.b.w)*4.f)*(1023.f/8.f)),1u,1023u);
        if(dot(s.b.xyz,s.b.xyz)>.5f){
            float3 u,v,w=float3(dot(s.b.xyz,ax),dot(s.b.xyz,ay),dot(s.b.xyz,az));
            sliceFrame(sliceWay(bits),u,v);
            float angle=atan2(dot(w,v),dot(w,u));
            if(angle<0)angle+=3.14159265f;
            turn=1u+(uint)round(saturate(angle/3.14159265f)*4094.f);
        }
    }
    return uint4(bits,asuint(f.w),mask|(pins<<8u)|(bend<<14u),sliceMark+turn);
}
void appendCube(float3 x,float3 y,float3 z,float3 p,Finish finish,uint tag,uint key,
                uint4 corners,uint cutFaces) {
    // Store the inverse material frame for surfaces that can leave the
    // wall. Their courses and mineral veins must rotate with the fragment.
    float4 binding=float4(0,0,0,1);
    float3 translation=0;
    if(tag&chipBit) {
        uint slot=tag&~chipBit;
        if(slot>=count){InterlockedAdd(report[5],1u);return;}
        if(slot<(uint)contact.y){
            Chip b=chips[slot];
            p=b.pos;
            x=rotate(b.q,x);y=rotate(b.q,y);z=rotate(b.q,z);
            finish.color=lerp(finish.color,float3(.28f,.19f,.13f),.18f)*(.77f+.19f*noise01(key));
            finish.roughness=max(.76f,finish.roughness);
            if(b.still>.44f)InterlockedAdd(report[3],1u);
        }
    }else if(tag!=0){
        Pose b=pose[tag];
        binding=float4(-b.q.xyz,b.q.w);
        translation=-b.offset;
        p=rotate(b.q,p)+b.offset;
        x=rotate(b.q,x);y=rotate(b.q,y);z=rotate(b.q,z);
    }
    bool shaped=any(corners!=0u);
    if(!visible(p,(corners.w>=sliceMark?1.25f:shaped?.84f:.5f)*length(x+y+z)))return;
    uint slot;
    InterlockedAdd(report[6],1u,slot);
    if(slot>=limit){InterlockedAdd(report[7],1u);return;}
    uint outputIndex;
    if(tag&chipBit){
        uint bin=(tag&~chipBit)%3u;
        uint start=limit-count+(count/3u)*bin+min(count%3u,bin);
        args.InterlockedAdd(24u+20u*bin,1u,outputIndex);
        outputIndex+=start;
    }else args.InterlockedAdd(4u,1u,outputIndex);
    if(outputIndex>=limit){InterlockedAdd(report[7],1u);return;}
    // Only Facades sets this bit during drawing. Shadows and camera culling
    // read these four rows and the owner tag only. The depth prefix ended
    // before this dispatch. Keep the atlas key in the unused second tag
    // component until Move finishes the visible records (at most 65535*128).
    [branch] if(!tag&&(mode&0x80000000u)){
        float3 profile=asfloat(corners.xyz);
        instances[outputIndex].x=float4(x,profile.x);
        instances[outputIndex].y=float4(y,profile.y);
        instances[outputIndex].z=float4(z,profile.z);
        instances[outputIndex].origin=float4(p,cutFaces==0xffffffffu?2.f:1.f);
        [branch]if(corners.w>=sliceMark){
            instances[outputIndex].x.w=float(corners.x);
            instances[outputIndex].z.w=float(corners.z);
            instances[outputIndex].origin.w=-33554432.f-4.f*float(corners.w-sliceMark);
        }
        instances[outputIndex].uvClamp.xy=float2(0,float(key+1u));
        return;
    }
    Instance o=(Instance)0;
    o.x=float4(x,0);o.y=float4(y,0);o.z=float4(z,0);o.origin=float4(p,1);
    finishCube(o,finish,stone,tag,(tag&chipBit)!=0,translation,binding);
    if(cutFaces==0xffffffffu){
        float3 profile=asfloat(corners.xyz);
        o.x.w=profile.x;o.y.w=profile.y;o.z.w=profile.z;o.origin.w=2.f;
    }else if(shaped){
        // Each pair of 12-bit corner offsets fits exactly in a float.
        // Negative w marks the specialised cube path in BOTH vertex stages.
        float4 packed=-(float4)(1u+corners);
        if(corners.w>=sliceMark)packed=float4(float(corners.x),asfloat(corners.y),float(corners.z),-33554432.f-4.f*float(corners.w-sliceMark));
        o.x.w=packed.x;o.y.w=packed.y;o.z.w=packed.z;o.origin.w=packed.w;
        o.normalW.x=float(cutFaces);
    }
    // F4 reads the same per-tile result on intact walls, the surviving
    // cells of a cut tile and the facing attached to each cell.
    if(reach<0&&!(tag&chipBit)){
        o.material=float4(0,.84,1,0);
        o.uv=float4(.72,.72,0,0);
        o.color=float4(finish.color,1);
        if(tag)o.color.rgb=float3(.24,.23,.22);
    }
    instances[outputIndex]=o;
    if(tag&chipBit)InterlockedAdd(report[1],1u);
    else if(tag!=0u)InterlockedAdd(report[2],1u);
}
// AI_NAV_CROWN_MOUNTAIN. The top stones of a mountain: how far their four upper
// corners are off, 4 bits each in 24ths of their height (Lab::Mountain).
bool shapedTop(uint tile){return finishes[tile].stone>1.5f&&finishes[tile].metal<0;}
uint topBits(uint tile){return (uint)(-finishes[tile].metal-.5f);}
// Whose it is what a hole left of a stone on top: that of the next one uphill that stands.
uint topHeir(uint tile){
    [loop]for(uint k=0;k<8u;++k){
        float r=finishes[tile].roughness;
        if(r<1.5f)break;
        uint next=(uint)(r-1.5f);
        if(next==tile||next>=nTiles)break;
        tile=next;
        uint own=owners[tiles[tile].base];
        if(!(own&chipBit))return own;
    }
    return absent;
}
uint4 topCorners(uint tile,float3 lo,float3 hi){
    uint bits=topBits(tile);
    uint4 corners=0;
    [unroll]for(uint j=0;j<8u;++j){
        uint3 s=(j>>uint3(0,1,2))&1u;
        uint3 q=8u;
        if(s.y&&bits!=0x8888u){
            q.y=(bits>>(4u*(s.x+2u*s.z)))&15u;
            // Sideways as well, by the place: the four stones about a corner agree.
            int3 v=(int3)round(lerp(lo,hi,(float3)s)*2.f);
            uint h=fold((uint)v.x*73856093u^(uint)v.z*83492791u);
            q.xz=uint2(4u+(h&7u),4u+((h>>8u)&7u));
        }
        corners[j/2u]|=(q.x|(q.y<<4u)|(q.z<<8u))<<((j&1u)*12u);
    }
    return corners;
}
Finish loadFinish(Finish f,uint tile){
    if(f.stone>1.5f){
        if(f.metal<0)f.polish=f.metal<-34952.5f&&f.metal>-34953.5f?1:2;   // rock of a mountain: 2, the stones on top (MassifStone)
        f.metal=max(0.f,f.metal);if(f.roughness>1.5f)f.roughness=.92f;}
    if(f.stone<-.5f)f.metal=f.polish=0;       // on wood these say how far it leans (Uncut)
    if(reach<0){
        float ratio=asfloat(owners[total+nTiles+tile]);
        float3 safe=float3(.032,.54,.165),warning=float3(1.17,.73,.025),danger=float3(1.75,.025,.011);
        float3 tint=lerp(safe,warning,smoothstep(.02,.65,ratio));
        tint=lerp(tint,danger,smoothstep(.65,1,ratio));
        f.color=ratio<0?float3(.27,.29,.34):tint;
    }
    return f;
}
[numthreads(128,1,1)]
void Facades(uint i:SV_DispatchThreadID){
    if(i>=nFaces){
        uint j=i-nFaces;
        if(j>=(uint)contact.z)return;
        Pose a=pose[(uint)contact.x+j];
        // Each grain was withdrawn from the heightfield by volume.
        // Normalize the three convex hulls (fracture_stone.hlsli) after
        // aspect scaling, using the exact indirect draw bin.
        uint bin=((uint)contact.y+j)%3u;
        float hull=bin==0u?.412697f:bin==1u?.265028f:.252238f;
        float h=a.q.w*pow(1.f/(1.33f*.78f*hull),1.f/3.f);
        float angle=length(a.offset);
        float4 q=float4(unitOr(a.offset,float3(0,1,0))*sin(angle*.5f),cos(angle*.5f));
        float3 x=rotate(q,float3(1.33f*h,0,0)),y=rotate(q,float3(0,.78f*h,0)),z=rotate(q,float3(0,0,h));
        Finish f=(Finish)0;
        f.color=lerp(float3(.148,.069,.029),float3(.284,.25,.241),float(a.id>>31u))*(.64f+.51f*noise01(a.id));
        f.roughness=.91f;f.stone=1;
        // Lumps of a soaked bank (CrownSeep.inl LumpSeed): sand, loam or
        // clay like the ground they came from, darker the wetter they are.
        [branch]if((a.id&0xfff00000u)==0x5a500000u){
            uint soil=(a.id>>18u)&3u;
            float wet=float((a.id>>14u)&15u)*(1.f/15.f);
            f.color=soil==0u?float3(.64f,.43f,.205f):soil==1u?float3(.36f,.22f,.125f):soil==2u?float3(.285f,.165f,.092f):float3(.8f,.84f,.9f);
            f.color*=(.84f+.28f*noise01(a.id))*lerp(float3(1,1,1),float3(.62f,.57f,.5f),wet); // the skin of the bank (SoakedSkin)
            f.roughness=.97f;f.stone=3;
        }
        appendCube(x,y,z,a.q.xyz,f,chipBit|((uint)contact.y+j),a.id,0,0);
        return;
    }
    Facing f=facings[i];
    uint host=cellTiles[f.cell],cut=owners[total+host];
    uint owner=owners[f.cell];
    // AI_NAV_FRACTURE_TRIM. A cornice or a pilaster hangs on one cell and is longer
    // than it. Once its wall is damaged each stretch of it goes with the cell that
    // it lies on: it breaks where the wall does, and is cut where the wall is.
    [branch]if(cut&&f.pad1==0&&finishes[host].stone>-.5f){
        Tile t=tiles[host];
        float3 size=float3(length(f.x),length(f.y),length(f.z));
        uint l=size.y>=max(size.x,size.z)?1u:size.x>=size.z?0u:2u;
        float3 way=l==0u?f.x:l==1u?f.y:f.z;
        Blade blade=(Blade)0;
        bool near_=false;
        if(cut>1u){
            blade=nearestBlade(cut,f.centre);
            near_=abs(beyond(blade,f.centre).w)<.5f*length(size)+.05f;
        }
        float cell=dot(abs(way),t.pitch)/max(size[l],.001f);
        uint pieces=clamp((uint)ceil(size[l]/(near_?min(.6f,.5f*cell):.5f*cell)),1u,16u);
        float3 step_=way/pieces;
        // A stone that flies takes along what lies on it, and not a strip that
        // reaches out over both its sides: that broke off.
        float3 along=abs(way)/max(size[l],.0001f),end_=t.lo+t.pitch*(float3)t.n;
        // All of it on one body: in one piece, as before.
        bool whole=!near_;
        uint first=absent;
        [loop]for(uint w=0;w<pieces;++w){
            uint3 at_=(uint3)clamp(floor((f.centre+step_*(w+.5f-.5f*pieces)-t.lo)/t.pitch),0.f,(float3)(t.n-1u));
            uint own=owners[t.base+at_.x+t.n.x*(at_.z+at_.y*t.n.z)];
            if(w&&own!=first)whole=false;
            float3 past=f.centre+step_*(w+.5f-.5f*pieces);
            if(own&&dot(max(0.f,max(t.lo-past,past-end_)),along)>.5f*cell)whole=false;
            first=own;
        }
        if(!whole){
            f.surface=facings[i].surface;
            if(reach<0)f.surface=loadFinish(f.surface,host);
            float3 hx=l==0u?step_:f.x,hy=l==1u?step_:f.y,hz=l==2u?step_:f.z;
            float3 ax=f.x/max(size.x,.0001f),ay=f.y/max(size.y,.0001f),az=f.z/max(size.z,.0001f);
            [loop]for(uint q=0;q<pieces;++q){
                float3 c=f.centre+step_*(q+.5f-.5f*pieces);
                uint3 at_=(uint3)clamp(floor((c-t.lo)/t.pitch),0.f,(float3)(t.n-1u));
                uint own=owners[t.base+at_.x+t.n.x*(at_.z+at_.y*t.n.z)],there=absent,wrong=0,pins=0;
                if(own&&dot(max(0.f,max(t.lo-c,c-end_)),along)>.5f*cell)continue;
                [branch]if(near_){
                    float side=beyond(blade,t.lo+((float3)at_+.5f)*t.pitch).w>=0?1.f:-1.f;
                    [unroll]for(uint e=0;e<8u;++e){
                        float3 u=(float3)((e>>uint3(0,1,2))&1u)-.5f;
                        if(beyond(blade,c+u.x*hx+u.y*hy+u.z*hz).w*side<0)wrong|=1u<<e;
                    }
                    // The other end of it, on the other side of a blade.
                    if(wrong&&blade.b.w<=0)[loop]for(uint k=1;k<t.n.y;++k){
                        uint y=side>0?at_.y-k:at_.y+k;
                        if(y>=t.n.y)break;
                        if(beyond(blade,t.lo+(float3(at_.x,y,at_.z)+.5f)*t.pitch).w*side<0){there=owners[t.base+at_.x+t.n.x*(at_.z+y*t.n.z)];break;}
                    }
                    float3 n=beyond(blade,c).xyz;
                    n=abs(float3(dot(n,ax),dot(n,ay),dot(n,az)));
                    uint loose=n.x>=max(n.y,n.z)?0u:n.y>=n.z?1u:2u;
                    pins=63u&~(3u<<(2u*loose));
                }
                [loop]for(uint r=0;r<2u;++r){
                    uint who=r?there:own,off=r?(~wrong&255u):wrong;
                    if(off==255u||(who&chipBit))continue;
                    uint4 words=0;
                    if(off)words=sliceWords(blade,c,ax,ay,az,off,pins);
                    appendCube(hx,hy,hz,c,f.surface,who,i,words,0);
                }
            }
            return;
        }
        owner=first;
    }
    if(owner&chipBit)return; // finish on crushed surfaces becomes the broken stone
    // Keep the two material rows outside the standing geometry fetch.
    f.surface=(Finish)0;
    [branch] if(owner||!(mode&0x80000000u)){
        f.surface=facings[i].surface;
        if(reach<0)f.surface=loadFinish(f.surface,host);
    }
    if(f.pad1!=0){
        appendCube(f.x,f.y,f.z,f.centre,f.surface,owner,i,uint4(asuint(float3(f.pad0,f.pad1,f.pad2)),0),0xffffffffu);
        return;
    }
    if(!owner){
        float3 size=float3(dot(f.x,f.x),dot(f.y,f.y),dot(f.z,f.z));
        float projected=min(size.x+size.y,min(size.y+size.z,size.x+size.z));
        float3 d=f.centre-eye;
        if(dot(d,d)>max(25000.f,projected*435600.f))return;
    }
    appendCube(f.x,f.y,f.z,f.centre,f.surface,owner,i,0,0);
}
[numthreads(128,1,1)]
void Uncut(uint i:SV_DispatchThreadID) {
    if(i>=nTiles)return;
    Tile t=tiles[i];
    if(owners[total+i])return;
    float3 s=t.hi-t.lo;
    // AI_NAV_CROWN_ELEMENTS_SWAY. A stem in the wind: how far its foot and its
    // top are off, in x and z, 12 bits each over 16 m (Device::Lean).
    [branch]if(finishes[i].stone<-.5f&&finishes[i].polish>0){
        float2 packed=float2(finishes[i].metal,finishes[i].polish),high=floor(packed/4096.f);
        float4 d=float4(packed-4096.f*high,high).xzyw*(16.f/4095.f)-8.f;
        // In slices along the line that it bends to: as the 2.4th power of the height
        // over the ground (Elements::Leaves). One slab was a stem with a knee in it.
        float foot=length(d.xy),top=length(d.zw);
        float grows=foot>.004f&&top>foot?pow(top/foot,1.f/2.4f)-1.f:0.f;
        uint n=top>.05f?6u:1u;
        float2 at=d.xy;
        // It keeps its length: what goes sideways comes down, here and below its foot.
        // (The stem of a cypress stood out of a crown that had bowed.)
        float len=s.y/float(n),y=t.lo.y;
        if(grows>0.f)y-=min(.4f*s.y/grows,.758f*foot*foot*grows/s.y);
        for(uint k=1u;k<=n;++k){
            float u=float(k)/float(n);
            float2 to=k==n?d.zw:grows>0.f?d.xy*pow(1.f+grows*u,2.4f):lerp(d.xy,d.zw,pow(u,2.4f));
            float2 go=to-at;
            float rise=sqrt(max(.04f*len*len,len*len-dot(go,go)));
            y+=rise;
            appendCube(float3(s.x,0,0),float3(go.x,rise,go.y),float3(0,0,s.z),
                       float3(.5f*(t.lo.x+t.hi.x)+.5f*(at.x+to.x),y-.5f*rise,.5f*(t.lo.z+t.hi.z)+.5f*(at.y+to.y)),
                       loadFinish(finishes[i],i),0u,i,0,0);
            at=to;
        }
        return;
    }
    if(shapedTop(i)){
        appendCube(float3(s.x,0,0),float3(0,s.y,0),float3(0,0,s.z),.5f*(t.lo+t.hi),loadFinish(finishes[i],i),0u,i,topCorners(i,t.lo,t.hi),0);
        return;
    }
    if(finishes[i].stone>1.5f){
        // The silhouette changes with bedding, not the world grid. Keep all
        // joint contact planes closed on average and break up the exposed cap.
        uint4 corners=0;
        [unroll]for(uint j=0;j<8u;++j){
            float3 c=lerp(t.lo,t.hi,float3((j>>uint3(0,1,2))&1u));
            float3 q=c*.071f;
            float3 offset=float3(sin(q.y+.66*q.z),sin(1.28*q.x-.78*q.z),cos(q.y-.81*q.x));
            offset+=.72f*sin(q.zxy*1.51f-q.yzx*.71f);
            uint3 bits=(uint3)(round(4.f*offset)+8.f);
            corners[j/2u]|=(bits.x|(bits.y<<4u)|(bits.z<<8u))<<((j&1u)*12u);
        }
        appendCube(float3(s.x,0,0),float3(0,s.y,0),float3(0,0,s.z),.5f*(t.lo+t.hi),loadFinish(finishes[i],i),0u,i,corners,0);
        return;
    }
    appendCube(float3(s.x,0,0),float3(0,s.y,0),float3(0,0,s.z),.5f*(t.lo+t.hi),loadFinish(finishes[i],i),0u,i,0,0);
}
// Three 3x3 slices traverse the longest horizontal dimension. Coordinates
// outside a tile repeat its edge label, so no load crosses into another tile.
struct SkinRow { uint3 first; uint stride,below,above; };
struct SkinSlice { uint3 lo,mid,hi; };
uint3 skinLabels(uint3 address){
    return uint3(owners[address.x],owners[address.y],owners[address.z]);
}
SkinSlice skinRead(SkinRow row,uint offset){
    uint3 address=row.first+offset*row.stride;
    SkinSlice s;
    s.lo=skinLabels(address-row.below);
    s.mid=skinLabels(address);
    s.hi=skinLabels(address+row.above);
    return s;
}
bool skinSame(SkinSlice s,uint owner){
    return all(s.mid==owner)&&all(s.lo==owner)&&all(s.hi==owner);
}
uint4 skinQuad(SkinSlice s,uint2 yz){
    uint3 a=yz.x?s.mid:s.lo,b=yz.x?s.hi:s.mid;
    return yz.y?uint4(a.yz,b.yz):uint4(a.xy,b.xy);
}

// One shared solution for every incident cell, even at a triple junction.
// Each of the twelve changes of label contributes a face centre. Average
// these centres in the original lattice, then add a bounded bedding relief
// only on broken axes. No camera, time, body id or impact order in the seed.
uint skinCorner(uint4 a,uint4 b,uint3 v,uint3 extent,uint tile,bool across){
    float4 x=(float4)(a!=b);
    float4 y=(float4)(uint4(a.xy,b.xy)!=uint4(a.zw,b.zw));
    float4 z=(float4)(uint4(a.xz,b.xz)!=uint4(a.yw,b.yw));
    float3 hits=float3(dot(x,1),dot(y,1),dot(z,1));
    float n=hits.x+hits.y+hits.z;
    const float4 u=float4(-1,-1,1,1),w=float4(-1,1,-1,1);
    float3 moment=float3(dot(y+z,u),dot(x,u)+dot(z,w),dot(x+y,w));
    float3 shift=moment*(13.f/max(1.f,n));
    uint h=fold(v.x*73856093u^v.y*19349663u^v.z*83492791u^tile*911u);
    float3 grit=(float3)((h>>uint3(0,10,20))&1023u)*(2.f/1023.f)-1.f;
    float3 bed=1.f-4.f*abs(frac(v.yzx*.173f-v.zxy*.119f+float3(.37f,.21f,.61f))-.5f);
    shift+=(3.4f*bed+2.25f*grit)*saturate(hits)*saturate(1.f-.095f*abs(shift));
    // Pin each original outside plane. The maximum quantised displacement
    // stays below half the minimum altitude of a unit face triangle.
    shift*=(float3)(v>0u)*(float3)(v<extent);
    shift*=min(1.f,7.f*rsqrt(max(1.f,dot(shift,shift))));
    uint3 q=(uint3)(round(across?shift:shift.zyx)+8.f);
    return q.x|(q.y<<4)|(q.z<<8);
}
[numthreads(128,1,1)]
void Fragments(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    Tile t;uint i;uint3 p;
    if(!locate(g,lane,t,i,p))return;
    if(!owners[total+t.source])return;
    uint owner=owners[i];
    uint slice=owners[total+t.source];
    // AI_NAV_FRACTURE_HOLE. A cell that a ball or a bore went through is drawn in
    // smaller ones, whose corners lie on it: the rim is round and not one straight
    // edge for each cell. What is left of a cell that has its middle in the hole
    // goes with the one behind it.
    [branch]if(slice>1u&&(owner&chipBit)==0||slice>1u&&owner==absent){
        float3 here=t.lo+t.pitch*((float3)p+.5f);
        Blade blade=nearestBlade(slice,here);
        float4 mid=beyond(blade,here);
        // What is solid only if the hole goes through it, not all that is near: a
        // whole hill of stones as tall as houses was drawn in little columns.
        float touch=.5f*dot(abs(mid.xyz),t.pitch);
        if(shapedTop(t.source))touch+=abs(mid.y)*(t.hi.y-t.lo.y)/3.f;
        [branch]if(blade.b.w>0&&(owner==absent?mid.w<0&&-mid.w<.55f*length(t.pitch):abs(mid.w)<touch)){
            if(owner==absent&&shapedTop(t.source)){
                owner=topHeir(t.source);
                if(owner&chipBit)return;
            }else if(owner==absent){
                float3 a=abs(mid.xyz)*t.pitch;
                int3 way=0;
                if(a.x>=max(a.y,a.z))way.x=mid.x>0?1:-1;else if(a.y>=a.z)way.y=mid.y>0?1:-1;else way.z=mid.z>0?1:-1;
                int3 q=(int3)p+way;
                if(any(q<0)||any(q>=(int3)t.n))return;
                owner=owners[t.base+q.x+t.n.x*(q.z+q.y*t.n.z)];
                if(owner&chipBit)return; // absent as well
            }
            uint3 k=(uint3)clamp(ceil(t.pitch/max(.45f,sqrt(.10f*blade.b.w))),1.f,4.f);
            bool top=shapedTop(t.source);
            float4 rise=0;
            if(top){
                uint bits=topBits(t.source);
                rise=((float4)((bits>>uint4(0,4,8,12))&15u)-8.f)*(t.hi.y-t.lo.y)/24.f;
                k=uint3(3,clamp((uint)ceil(t.pitch.y/2.2f),2u,28u),3);
            }
            float3 part=t.pitch/(float3)k;
            Finish skin=loadFinish(finishes[t.source],t.source);
            [loop]for(uint m=0;m<k.x*k.y*k.z;++m){
                uint3 q=uint3(m%k.x,(m/k.x)%k.y,m/(k.x*k.y));
                float3 c=t.lo+t.pitch*(float3)p+part*((float3)q+.5f);
                float2 lean=0;
                if(top){                            // each up to the slope
                    float2 u=(c.xz-t.lo.xz)/(t.hi.xz-t.lo.xz);
                    float high=t.hi.y-t.lo.y+lerp(lerp(rise.x,rise.y,u.x),lerp(rise.z,rise.w,u.x),u.y);
                    part.y=high/(float)(k.y*t.n.y);
                    c.y=t.lo.y+part.y*((float)(p.y*k.y+q.y)+.5f);
                    lean=float2(lerp(rise.y-rise.x,rise.w-rise.z,u.y),lerp(rise.z-rise.x,rise.w-rise.y,u.x))
                        *(float)(p.y*k.y+q.y+1u)/((float)(k.y*t.n.y)*(float2)(k.xz*t.n.xz));
                }
                if(beyond(blade,c).w<=0)continue;
                uint mask=0,pins=0,faces=0;
                [unroll]for(uint a=0;a<3u;++a){
                    float3 go=0;
                    go[a]=part[a];
                    bool low=p[a]>0u||q[a]>0u,high=p[a]+1u<t.n[a]||q[a]+1u<k[a];
                    if(!low)pins|=1u<<(2u*a);else if(beyond(blade,c-go).w<=0)faces|=1u<<(2u*a);
                    if(!high)pins|=2u<<(2u*a);else if(beyond(blade,c+go).w<=0)faces|=2u<<(2u*a);
                }
                [unroll]for(uint j=0;j<8u;++j){
                    uint3 s=(j>>uint3(0,1,2))&1u;
                    float4 f=beyond(blade,c+((float3)s-.5f)*part);
                    // None of it stays in the hole. But one that is held in a side of
                    // the tile where the hole runs along that would slide far off.
                    float3 loose=f.xyz*(1.f-(float3)((pins>>(uint3(0,2,4)+s))&1u));
                    if(f.w<.5f*dot(abs(f.xyz),part)-.0005f&&dot(loose,loose)>.14f)mask|=1u<<j;
                }
                uint4 words=0;
                if(mask)words=sliceWords(blade,c,float3(1,0,0),float3(0,1,0),float3(0,0,1),mask,pins);
                if(mask)lean=0;                     // its corners are where the hole has them
                appendCube(float3(part.x,lean.x,0),float3(0,part.y,0),float3(0,lean.y,part.z),c,skin,owner,i,words,faces);
            }
            return;
        }
    }
    if(owner==absent)return; // fines left the solid stream permanently
    bool across=t.n.x>=t.n.z;
    uint n=1,cutFaces=0;
    uint4 corners=0;
    [branch]if(shapedTop(t.source)&&(owner&chipBit)==0){
        if(t.count==1u)corners=topCorners(t.source,t.lo,t.hi);
        else{
            // Every cell of it up to its share of the slope, and leaning as that does.
            uint bits=topBits(t.source);
            float4 rise=((float4)((bits>>uint4(0,4,8,12))&15u)-8.f)*(t.hi.y-t.lo.y)/24.f;
            float2 u=((float2)p.xz+.5f)/(float2)t.n.xz;
            float share=(t.hi.y-t.lo.y+lerp(lerp(rise.x,rise.y,u.x),lerp(rise.z,rise.w,u.x),u.y))/(float)t.n.y;
            float2 lean=float2(lerp(rise.y-rise.x,rise.w-rise.z,u.y),lerp(rise.z-rise.x,rise.w-rise.y,u.x))
                *(float)(p.y+1u)/((float)t.n.y*(float2)t.n.xz);
            float3 at=t.lo+t.pitch*((float3)p+.5f);
            at.y=t.lo.y+share*((float)p.y+.5f);
            appendCube(float3(t.pitch.x,lean.x,0),float3(0,share,0),float3(0,lean.y,t.pitch.z),at,
                loadFinish(finishes[t.source],t.source),owner,i,0,0);
            return;
        }
    }else if(slice>1u&&(owner&chipBit)==0){
        // The lattice ends in steps along a cut. Every corner of it that is nearer
        // to the plane than half a cell has the two sides about it, so it belongs
        // on the plane, whichever cell asks. Runs are not merged in such a tile.
        float3 here=t.lo+t.pitch*((float3)p+.5f);
        Blade blade=nearestBlade(slice,here);
        float4 mid=beyond(blade,here);
        [branch]if(blade.b.w<=0&&abs(mid.w)<1.3f*dot(abs(mid.xyz),t.pitch)){
            uint mask=0,pins=0,faces=0;
            [unroll]for(uint j=0;j<8u;++j){
                float3 half_=((float3)((j>>uint3(0,1,2))&1u)-.5f)*t.pitch;
                float4 f=beyond(blade,here+half_);
                if(abs(f.w)<.5f*dot(abs(f.xyz),t.pitch)-.0005f)mask|=1u<<j;
            }
            [unroll]for(uint a=0;a<3u;++a){
                uint step_=a==0u?1u:a==1u?t.n.x*t.n.z:t.n.x;
                bool low=p[a]>0u,high=p[a]+1u<t.n[a];
                // Bits of a face as in the vertex shader: x 0/1, y 2/3, z 4/5.
                if(!low)pins|=1u<<(2u*a);else faces|=(owners[i-step_]!=owner?1u:256u)<<(2u*a);
                if(!high)pins|=2u<<(2u*a);else faces|=(owners[min(i+step_,total-1u)]!=owner?2u:512u)<<(2u*a);
            }
            if(mask)corners=sliceWords(blade,here,float3(1,0,0),float3(0,1,0),float3(0,0,1),mask,pins);
            cutFaces=faces;
        }
    }else if((owner&chipBit)==0){
        uint3 q=across?p:p.zyx,extent=across?t.n:t.n.zyx;
        uint level=t.n.x*t.n.z,other=across?t.n.x:1u;
        SkinRow row;
        row.stride=across?1u:t.n.x;
        uint first=i-q.x*row.stride;
        row.first=uint3(first-(q.z?other:0u),first,first+(q.z+1u<extent.z?other:0u));
        row.below=q.y?level:0u;
        row.above=q.y+1u<extent.y?level:0u;
        uint last=extent.x-1u;
        SkinSlice a=skinRead(row,max(1u,q.x)-1u);
        SkinSlice b=skinRead(row,q.x);
        SkinSlice c=skinRead(row,min(last,q.x+1u));
        [branch]if(skinSame(a,owner)&&skinSame(b,owner)&&skinSame(c,owner)){
            // Merge only runs whose every corner is untouched. The nearest
            // non-uniform slice ends a run one cell before the actual cut.
            if(q.x>0u){
                if(skinSame(skinRead(row,max(2u,q.x)-2u),owner))return;
            }
            [loop]while(q.x+n<=last){
                if(!skinSame(skinRead(row,min(last,q.x+n+1u)),owner))break;
                ++n;
            }
            // AI_NAV_PHYSICS_RENDER_INTERIOR. A run whose six face
            // neighbours are all real cells of the same owner inside this
            // tile is enclosed on every side: no view or light can see it.
            // skinRead repeats edge labels outside the tile, so a run on
            // the tile boundary is NOT known to be enclosed and stays.
            bool enclosed=q.x>0u&&q.x+n-1u<last&&
                          q.y>0u&&q.y+1u<extent.y&&q.z>0u&&q.z+1u<extent.z;
            if(enclosed){InterlockedAdd(report[8],n);InterlockedAdd(report[9],n);return;}
        }else{
            uint x=(a.mid.y!=owner?1u:0u)|(c.mid.y!=owner?2u:0u);
            uint y=(b.lo.y!=owner?4u:0u)|(b.hi.y!=owner?8u:0u);
            uint z=(b.mid.x!=owner?1u:0u)|(b.mid.z!=owner?2u:0u);
            cutFaces=y|(across?x|(z<<4):z|(x<<4));
            // AI_NAV_PHYSICS_RENDER_INTERIOR. Faces whose neighbour is a
            // real cell of the same owner inside this tile are internal.
            // Bits 8..13 mark them for the vertex shader, which drops them.
            // Tile-boundary faces are never marked: the label there is
            // only repeated, so the true neighbour is unknown.
            uint ix=(q.x>0u?1u:0u)|(q.x<last?2u:0u);
            uint iy=(q.y>0u?4u:0u)|(q.y+1u<extent.y?8u:0u);
            uint iz=(q.z>0u?1u:0u)|(q.z+1u<extent.z?2u:0u);
            uint inside=iy|(across?ix|(iz<<4):iz|(ix<<4));
            cutFaces|=(inside&~cutFaces&63u)<<8;
            [unroll]for(uint j=0;j<8u;++j){
                uint3 side=(j>>uint3(0,1,2))&1u;
                uint3 k=across?side:side.zyx;
                uint4 inner=skinQuad(b,k.yz);
                uint4 left=k.x?inner:skinQuad(a,k.yz);
                uint4 right=k.x?skinQuad(c,k.yz):inner;
                uint value=skinCorner(left,right,q+k,extent,t.source,across);
                corners[j/2u]|=value<<((j&1u)*12u);
            }
        }
    }
    InterlockedAdd(report[8],n);
    float3 s=t.pitch*float3(across?n:1,1,across?1:n);
    float3 centre=t.lo+t.pitch*(float3)p+.5f*s;
    appendCube(float3(s.x,0,0),float3(0,s.y,0),float3(0,0,s.z),centre,loadFinish(finishes[t.source],t.source),owner,i,corners,cutFaces);
}

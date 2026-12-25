// Crown valley, metre-space terrain. The live grid is read only by compute
// and vertex stages. Colour, depth and shadow use the same triangle lattice.
#include "shadow_receiver_plane.hlsli"
#include "../Physics/PhysicsWaterBed.h"
#ifdef CROWN_WATER_LAYERS
#include "physics_water_fields.hlsli"
#endif
cbuffer View : register(b0) {
    float4x4 VP;
    float2 origin;
    uint2 extent;
    float pitch;
    uint doCull;
    uint waterFields;  // AI_NAV_PHYSICS_WATER: depth | u << 8 | w << 16 (field indices)
    float clock;       // seconds, for the water ripples
#ifdef CROWN_WATER_LAYERS
    float4 screen;
    uint4 waterWindow;
    uint civicPaving;
#endif
};
cbuffer ShadowFrame : register(b1) {
    float4x4 lightVP[4];
    float4 sun;
    float4 shadowParams;
    float4 splits;
    float4 cascadeParams;
};
cbuffer Lights : register(b2) {
    float4 eye;
    float4 lightParams;
    float4 lightPos[16];
    float4 lightColor[16];
};
StructuredBuffer<float> live : register(t0);
StructuredBuffer<float> datum : register(t1);
ByteAddressBuffer tiles : register(t2);
ByteAddressBuffer water : register(t4);   // Phys::GpuWater state (physics_water.hlsl fields)
Texture2DArray sunMap : register(t3);
#if defined(CROWN_FLIP)
SamplerState waterLinear:register(s0);
SamplerState waterRepeat:register(s1);
// AI_NAV_CROWN_LATTICE. What random4 works out, for 1024 x 1024 cells around the
// origin (Horizon::State::Lattice): one read for fifty lines of arithmetic, and
// a pixel of ground asks fifteen times, one of water thirty. The same pattern.
Texture2D<float> latticeTable:register(t19);
#endif

static const uint side=32;
static const uint header=20;  // D3D12_DRAW_INDEXED_ARGUMENTS
uint indexOf(uint2 p) { return p.x+p.y*extent.x; }
// AI_NAV_PHYSICS_WATER. Water fields on the same lattice as the ground.
float waterField(uint field,uint i) { return asfloat(water.Load(4*(field*extent.x*extent.y+i))); }
float waterDepth(uint i) { return waterField(waterFields&255u,i); }
// AI_NAV_WATER_SLOPE. The top of the water under a point, between the columns
// around it, and how far off that a point is, square to it (physics_flip.hlsl).
float waterOver(float3 p,uint own){
    float2 g=clamp((p.xz-origin)/pitch,0,float2(extent)-1.001);
    uint2 c=uint2(g);float2 f=g-c,tilt=0,lean=0;
    float base=waterField(LEVEL,own),sum=0,deep=max(.1,waterDepth(own));
    [unroll]for(uint k=0;k<4;++k){
        uint i=indexOf(c+uint2(k&1u,k>>1u));
        float level=waterField(LEVEL,i);
        float h=waterDepth(i);
        deep=max(deep,h);
        if(h<.05)level=min(level,base);
        sum+=((k&1u)?f.x:1-f.x)*((k>>1u)?f.y:1-f.y)*level;
        tilt+=float2((k&1u)?live[i]:-live[i],(k>>1u)?live[i]:-live[i]);
        lean+=float2((k&1u)?level:-level,(k>>1u)?level:-level);
    }
    float drop=dot(tilt,tilt),runs=smoothstep(.2,.6,dot(lean,tilt)/max(1.e-3,drop))*smoothstep(.4,.8,.5*sqrt(drop)/deep);
    float across=lerp(1,1/sqrt(1+drop/(4*pitch*pitch)),runs);
    return (p.y-lerp(base,sum,smoothstep(.01,.06,1-across)))*across;
}
#ifdef CROWN_WATER_LAYERS
float deckDepth(uint i) {return waterField(OVER+(waterFields&1u),i);}
bool coveredColumn(uint i) {return water.Load(4*(UPPER_FLOOR*extent.x*extent.y+i))!=0u;}
float channelDepth(uint i){
    return min(waterDepth(i),max(0,waterField(LEVEL,i)-live[i]));
}
float roadSurface(uint i) {
    uint raw=water.Load(4*(UPPER_FLOOR*extent.x*extent.y+i));
    return raw?asfloat(raw^((raw&0x80000000u)!=0u?0x80000000u:0xffffffffu)):waterDryLevel;
}
#endif
// The bed the solver sees (physics_water.hlsl bed()): the ground, or the
// roof of a standing structure whose lowest solid reaches the ground.
float waterBed(uint i) {
    const uint n=extent.x*extent.y;
    const uint lo=water.Load(4*(9u*n+i));
    const float g=live[i];
#ifdef CROWN_WATER_LAYERS
    return lo==0u?g+1:g;
#else
    const float bottom=lo==0xffffffffu?3.4e38:asfloat(lo^((lo&0x80000000u)!=0u?0x80000000u:0xffffffffu));
    const uint hiKey=water.Load(4*(10u*n+i));
    const float top=asfloat(hiKey^((hiKey&0x80000000u)!=0u?0x80000000u:0xffffffffu));
    return bottom<g+1.5?max(g,top):g;
#endif
}
float3 pointAt(uint2 p,float h) {
    float2 xz=origin+pitch*float2(p);
    return float3(xz.x,h,xz.y);
}
#if defined(CROWN_CULL)
RWByteAddressBuffer outputTiles : register(u0);
bool outside(float4 plane,float3 center,float3 halfSize) {
    return dot(plane,float4(center,1))+dot(abs(plane.xyz),halfSize)<-0.001;
}
// Sortable IEEE float keys preserve negative elevations with uint atomics.
uint key(float f) {
    uint u=asuint(f);
    return u^((u&0x80000000u)!=0u?0xffffffffu:0x80000000u);
}
float unkey(uint u) { return asfloat(u^((u&0x80000000u)!=0u?0x80000000u:0xffffffffu)); }
groupshared uint bottomKey;
groupshared uint topKey;
[numthreads(8,8,1)]
void SelectTiles(uint3 block:SV_GroupID,uint lane:SV_GroupIndex) {
    if (lane==0) { bottomKey=0xffffffffu; topKey=0u; }
    GroupMemoryBarrierWithGroupSync();
    const uint2 first=block.xy*side;
    const uint2 last=min(first+side,extent-1);
    float lo=3.402823e38,hi=-3.402823e38;
    // Shared edges are real samples, including the final partial block.
    [loop] for (uint i=lane;i<(side+1)*(side+1);i+=64) {
        uint2 p=first+uint2(i%(side+1),i/(side+1));
        if (all(p<=last)) {
            float h=live[indexOf(p)];
            lo=min(h,lo); hi=max(h,hi);
        }
    }
    InterlockedMin(bottomKey,key(lo));
    InterlockedMax(topKey,key(hi));
    GroupMemoryBarrierWithGroupSync();
    if (lane!=0) return;
    if (doCull!=0) {
        float3 a=pointAt(first,unkey(bottomKey)),b=pointAt(last,unkey(topKey));
        float3 c=(a+b)*.5,r=(b-a)*.5;
        if (outside(VP[3]+VP[0],c,r) || outside(VP[3]-VP[0],c,r) ||
            outside(VP[3]+VP[1],c,r) || outside(VP[3]-VP[1],c,r) ||
            outside(VP[2],c,r) || outside(VP[3]-VP[2],c,r)) return;
    }
    uint slot;
    outputTiles.InterlockedAdd(4,1,slot);
    outputTiles.Store(header+4*slot,first.x|(first.y<<16));
}
#ifdef CROWN_WATER_LAYERS
#include "../Physics/PhysicsWaterSurface.h"
// Two commands share a list with a fixed capacity of two tickets per cell.
// Interior grows forward, boundary grows backward. No separate edge pool.
void appendSheet(uint i,uint links,uint layer){
    uint sides=OpenSides(links,layer);
    uint slot;
    outputTiles.InterlockedAdd(sides?24u:4u,1,slot);
    if(sides)slot=2u*extent.x*extent.y-1u-slot;
    outputTiles.Store(sheetHeader+4u*slot,i|(layer<<31u)|(sides<<24u));
}
[numthreads(8,8,1)]
void SelectWater(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=waterWindow.zw))return;
    id.xy+=waterWindow.xy;
    uint i=indexOf(id.xy);
    uint history=water.Load(4*(SHORE_HISTORY*extent.x*extent.y+i));
    float h=waterDepth(i),u=deckDepth(i);
    if(max(h,u)<=.002&&(history>>20u)==0)return;
    float d=max(channelDepth(i),bankFilm(bankCover(history,false)));
    if(coveredColumn(i))u=max(u,bankFilm(bankCover(history,true)));
    if(max(d,u)<=.002)return;
    float lo=live[i],hi=max(waterField(LEVEL,i),roadSurface(i)+u);
    if(doCull!=0){
        float3 c=pointAt(id.xy,.5*(lo+hi));
        // Include steep neighbouring wave crests. Dry wall heights do
        // not become surface vertices and cannot shrink the visible hull.
        float3 r=float3(pitch,.5*abs(hi-lo)+max(4*pitch,h+u),pitch);
        if(outside(VP[3]+VP[0],c,r)||outside(VP[3]-VP[0],c,r)||
           outside(VP[3]+VP[1],c,r)||outside(VP[3]-VP[1],c,r)||
           outside(VP[2],c,r)||outside(VP[3]-VP[2],c,r))return;
    }
    uint links=water.Load(4u*(SHEET_LINKS*extent.x*extent.y+i));
    if(d>.002&&!(links&0x10000u))appendSheet(i,links,0);
    if(u>.002)appendSheet(i,links,1);
}
#else
// The tiles that hold any water, by the same frustum test on the water surface.
groupshared uint wetLanes;
[numthreads(8,8,1)]
void SelectWater(uint3 block:SV_GroupID,uint lane:SV_GroupIndex) {
    if (lane==0) { bottomKey=0xffffffffu; topKey=0u; wetLanes=0u; }
    GroupMemoryBarrierWithGroupSync();
    const uint2 first=block.xy*side;
    const uint2 last=min(first+side,extent-1);
    float lo=3.402823e38,hi=-3.402823e38;
    uint wet=0;
    [loop] for (uint i=lane;i<(side+1)*(side+1);i+=64) {
        uint2 p=first+uint2(i%(side+1),i/(side+1));
        if (all(p<=last)) {
            uint k=indexOf(p);
            float d=waterDepth(k),g=waterBed(k);
            if (d>.01) { wet=1; lo=min(live[k],lo); hi=max(g+d,hi); }
        }
    }
    if (wet) {
        InterlockedOr(wetLanes,1u);
        InterlockedMin(bottomKey,key(lo-1));
        InterlockedMax(topKey,key(hi+1));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane!=0 || wetLanes==0u) return;
    if (doCull!=0) {
        float3 a=pointAt(first,unkey(bottomKey)),b=pointAt(last,unkey(topKey));
        float3 c=(a+b)*.5,r=(b-a)*.5;
        if (outside(VP[3]+VP[0],c,r) || outside(VP[3]-VP[0],c,r) ||
            outside(VP[3]+VP[1],c,r) || outside(VP[3]-VP[1],c,r) ||
            outside(VP[2],c,r) || outside(VP[3]-VP[2],c,r)) return;
    }
    uint slot;
    outputTiles.InterlockedAdd(4,1,slot);
    outputTiles.Store(header+4*slot,first.x|(first.y<<16));
}
#endif
#else

uint2 vertexAt(uint id,uint instance) {
    uint first=tiles.Load(header+instance*4);
    uint2 start=uint2(first&0xffff,(first>>16)&0x7fffu);
    return min(start+uint2(id%(side+1),id/(side+1)),extent-1);
}
float4 CasterVS(uint id:SV_VertexID,uint instance:SV_InstanceID):SV_POSITION {
    uint2 p=vertexAt(id,instance);
    return mul(VP,float4(pointAt(p,live[indexOf(p)]),1));
}
struct Surface {
    float4 clip:SV_POSITION;
    float3 p:TEXCOORD0;
    float4 slope:TEXCOORD1; // gradients, concavity, change in elevation
    float2 relief:TEXCOORD2; // positive in gullies, negative on spurs
    float paving:TEXCOORD3; // authored streets and courtyard edges
    float disturbed:TEXCOORD4;
    float2 strata:TEXCOORD5; // dry sand and cohesive clay coverage
#if defined(CROWN_SOAK)
    float4 soak:TEXCOORD6;   // how full of water, how soft, how churned, how cracked
    float4 slip:TEXCOORD7;   // m/s of its surface, mud from elsewhere, metres off the coarse ground
#endif
};
// Two scales of signed relief. Compare opposing slopes rather than absolute
// heights, so a flat royal court and a low meadow can both receive sunlight.
float reliefAt(uint2 p,float h,uint radius) {
    uint2 a=max(p,radius)-radius,b=min(p+radius,extent-1u);
    float2 nearSide=float2(live[indexOf(uint2(a.x,p.y))],live[indexOf(uint2(p.x,a.y))]);
    float2 farSide=float2(live[indexOf(uint2(b.x,p.y))],live[indexOf(uint2(p.x,b.y))]);
    float2 slope=(nearSide-h)/float2(max(1u,p-a))+(farSide-h)/float2(max(1u,b-p));
    return clamp((slope.x+slope.y)*(.25/pitch),-1,1);
}
#if defined(CROWN_SOAK)
void soakAt(uint2 p,out float4 soak,out float4 slip,inout float2 strata);
bool soakFine(uint2 p);
float mudShift(float2 xz,float churn,float2 slip,float clay);
float surgeGround(uint2 p,float y);
float runningMud(inout float3 p,inout float2 slope,inout float4 soak,inout float4 slip,inout float2 strata);
#endif
Surface lattice(uint2 p) {
    uint2 a=max(p,1u)-1u,b=min(p+1u,extent-1u);
    uint i=indexOf(p);
    float y=live[i];
    float west=live[indexOf(uint2(a.x,p.y))],east=live[indexOf(uint2(b.x,p.y))];
    float north=live[indexOf(uint2(p.x,b.y))],south=live[indexOf(uint2(p.x,a.y))];
    float2 gradient=float2(east-west,north-south)/(float2(b-a)*pitch);
    Surface o;
    o.p=pointAt(p,y);
    o.clip=mul(VP,float4(o.p,1));
    o.slope=float4(gradient,(west+east+north+south-4*y)*(.25/pitch),y-datum[i]);
    o.relief=float2(reliefAt(p,y,6),reliefAt(p,y,23));
    float cover=datum[i+extent.x*extent.y],soil=BedLayer(cover);
    o.paving=BedPaving(cover);
    o.strata=saturate(1-abs(soil-float2(1,3)));
    o.disturbed=0;
    [branch] if(waterFields==0xffffffffu)
        o.disturbed=float((water.Load(i&~3u)>>(8u*(i&3u)))&255u);
    // Before a film is thick enough to form a surface, the actual
    // lower-layer depth changes the stone or soil beneath the stream.
    // Interpolate bounded response, never the height of a visiting wave.
    else if(waterFields&0x100u){
        float depth=max(0.,waterDepth(i));
        float moisture=depth/(.0025+depth);
#ifdef CROWN_WATER_LAYERS
        uint stamp=water.Load(4*(SHORE_HISTORY*extent.x*extent.y+i))&0xfffffu;
        float age=max(0.,clock-.25*(float(stamp)-1.));
        float retained=stamp?.83*(1-smoothstep(.6,23.5,age)):0.;
        moisture=max(moisture,retained);
#endif
        o.disturbed=-moisture;
    }
#if defined(CROWN_SOAK)
    soakAt(p,o.soak,o.slip,o.strata);
#endif
    return o;
}
Surface SurfaceVS(uint id:SV_VertexID,uint instance:SV_InstanceID) {
    uint2 p=vertexAt(id,instance);
    Surface o=lattice(p);
#if defined(CROWN_SOAK)
    // Out of the way below the fine mesh.
    [branch]if(o.soak.z>0&&soakFine(p)){
        o.p.y-=3;
        o.clip=mul(VP,float4(o.p,1));
    }
#endif
    return o;
}
#if defined(CROWN_SOAK)
// The ground below soil that runs over it. slip.w: how far that is below what
// the coarse mesh shows.
Surface bankLattice(uint2 p) {
    Surface o=lattice(p);
    [branch]if(tiles.Load(4)){
        uint2 a=max(p,1u)-1u,b=min(p+1u,extent-1u),w=uint2(a.x,p.y),e=uint2(b.x,p.y),s=uint2(p.x,a.y),n=uint2(p.x,b.y);
        float y=surgeGround(p,live[indexOf(p)]);
        o.slip.w=y-o.p.y;
        o.p.y=y;
        o.slope.xy=float2(surgeGround(e,live[indexOf(e)])-surgeGround(w,live[indexOf(w)]),
                          surgeGround(n,live[indexOf(n)])-surgeGround(s,live[indexOf(s)]))/(float2(b-a)*pitch);
    }
    return o;
}
// Two by two columns of cracked ground, one sixteenth of a column fine.
Surface BankVS(uint id:SV_VertexID,uint instance:SV_InstanceID) {
    uint first=tiles.Load(tiles.Load(0)+4*instance);
    float2 f=float2(id%(side+1),id/(side+1))*(1./16.);
    uint2 c=min(uint2(f),1u);
    float2 t=f-float2(c);
    c+=uint2(first&0xffffu,first>>16u);
    // The same two triangles as the coarse ground (Heightfield::Sample).
    bool upper=t.y>=t.x;
    Surface o=bankLattice(c),q=bankLattice(c+(upper?uint2(0,1):uint2(1,0))),r=bankLattice(c+1u);
    float w0=upper?1-t.y:1-t.x,w1=abs(t.y-t.x),w2=min(t.x,t.y);
#define BLEND(v) o.v=w0*o.v+w1*q.v+w2*r.v
    BLEND(p);BLEND(slope);BLEND(relief);BLEND(paving);BLEND(disturbed);BLEND(strata);BLEND(soak);BLEND(slip);
#undef BLEND
    float off=runningMud(o.p,o.slope.xy,o.soak,o.slip,o.strata);
    float3 rise=float3(mudShift(o.p.xz,o.soak.z,o.slip.xy,o.strata.y),
        mudShift(o.p.xz+float2(.12,0),o.soak.z,o.slip.xy,o.strata.y),mudShift(o.p.xz+float2(0,.12),o.soak.z,o.slip.xy,o.strata.y));
    o.slip.w+=off+rise.x;
    o.p.y+=rise.x;
    o.slope.xy+=(rise.yz-rise.x)*(1./.12);
    o.clip=mul(VP,float4(o.p,1));
    return o;
}
#endif

// Continuous, non-tiled pigment fields. Work in integer lattice coordinates
// so detail survives flight and never swims relative to the ground.
float4 random4(int2 cell) {
#if defined(CROWN_FLIP)
    return latticeTable.GatherRed(waterRepeat,(float2(cell&1023)+1)*(1./1024)).wzxy;
#endif
    uint4 h=uint4(cell.x,cell.x+1,cell.x,cell.x+1)*0x8da6b343u+
            uint4(cell.y,cell.y,cell.y+1,cell.y+1)*0xd8163841u;
    h=(h^(h>>16))*0x7feb352du;
    h=(h^(h>>15))*0x846ca68bu;
    return float4(h^(h>>16))*(1.0/4294967296.0);
}
float noise2(float2 p) {
    float2 f=frac(p);
    f=f*f*(3-2*f);
    float4 h=random4(int2(floor(p)));
    float2 x=lerp(h.xz,h.yw,f.x);
    return lerp(x.x,x.y,f.y);
}
float2 tilt(float2 p) { return float2(.8*p.x-.6*p.y,.6*p.x+.8*p.y); }
// Blend orthogonal rock faces on steep cuts instead of dragging the
// lowland grain vertically up a newly exposed wall.
float mineral(float3 p,float3 n) {
    float3 w=n*n;
    w*=w;
    w/=max(1.e-6,w.x+w.y+w.z);
    float grain=noise2(tilt(p.xz));
    [branch] if (w.y<.996) {
        float strata=noise2(p.zy+float2(37,11));
        float facets=noise2(tilt(p.xy)+float2(-23,17));
        grain=dot(w,float3(strata,grain,facets));
    }
    return grain;
}
float band(float d,float w,float aa) {
    return 1-smoothstep(w-aa,w+aa,abs(d));
}
// Preserve line coverage as narrow metal strips fall below a pixel.
float inlay(float d,float w,float aa) {
    return band(d,w,aa)*saturate(w/max(aa,.0001));
}
float boxMask(float2 p,float2 radius,float softness) {
    float2 d=abs(p)-radius;
    return 1-smoothstep(-softness,softness,max(d.x,d.y));
}
struct Finish {
    float3 rgb;
    float bump;
    float sheen;
};

// Staggered split limestone. Each course varies in length and offset.
// Fillets and brass are filtered in world-space metres at glancing angles.
float ceremonialAxis(float z){
    float u=saturate(z<-230?(z+790)/560:(z+230)/476);
    float s=sin(3.14159265*u);
    return (z<-230?17:-16)*s*s;
}
Finish Paving(float2 p,float aa,float stain,float wear,float court,float axial,float transverse) {
    float2 uv=transverse>axial?p.yx:p;
    float2 q=uv;
    float imperial=step(.5,max(court,axial));
    float rowHeight=lerp(.32,.50,imperial);
    q.y/=rowHeight;
    float4 course=random4(int2(floor(q.y),-91));
    float width=lerp(.60,.90,imperial)*(.86+.28*course.x);
    q.x=q.x/width+course.z;
    float4 slab=random4(int2(floor(q)));
    float2 joint=(.5-abs(frac(q)-.5))*float2(width,rowHeight);
    float dist=min(joint.x,joint.y);
    float detail=1-smoothstep(.16,.85,aa/rowHeight);
    float seam=inlay(dist,.0075,aa)*detail;
    float chamfer=inlay(dist,.023,aa)*detail;
    float3 granite=lerp(float3(.26,.215,.142),float3(.47,.391,.227),stain);
    float3 limestone=lerp(float3(.428,.319,.156),float3(.814,.642,.368),stain);
    float3 base=lerp(granite,limestone,saturate(.22+.54*imperial+.24*axial));
    base*=1+detail*(slab.x-.5)*.27;
    float across=axial>.5?abs(p.x-ceremonialAxis(p.y)):abs(p.y+230);
    float ceremonial=max(axial,transverse);
    float ribbon=band(across-11.45,.38,aa)*ceremonial;
    float gilt=(inlay(abs(across-11.45)-.37,.064,aa)+
                inlay(across-13.7,.083,aa))*ceremonial;
    float brass=abs(frac((p.y+.1)/6.0)-.5)*6.0;
    float tread=inlay(brass,.035,aa)*axial;
    float leaf=abs(abs(frac(p.y/1.2)-.5)*1.2-abs(across-11.45));
    gilt+=inlay(leaf,.046,aa)*ribbon+.76*tread;
    float seal=length(float2(across,brass));
    ribbon+=axial*band(seal-1.08,.135,aa);
    gilt+=axial*(inlay(seal-.93,.055,aa)+inlay(seal-1.23,.052,aa));
    // A stepped bronze border follows the level core of the south terrace.
    // The northern exit is open where the avenue continues down the slope.
    float2 terrace=abs(p-float2(0,-1317));
    float edging=max(max(terrace.x-79,terrace.y-78),.707107*(terrace.x+terrace.y-145));
    float surround=(1-axial)*court;
    ribbon=max(ribbon,band(edging,.60,aa)*surround);
    gilt=max(gilt,inlay(abs(edging)-.53,.076,aa)*surround);
    float2 v=p-float2(0,p.y<0?-1336:338);
    float radius=length(v);
    float2 folded=abs(v);
    float spine=max(max(folded.x,folded.y),.707107*(folded.x+folded.y));
    float petal=min(min(folded.x,folded.y),.707107*abs(folded.x-folded.y));
    float star=spine+2.63*petal;
    float dial=band(radius,10.4,aa)*court;
    ribbon=lerp(ribbon,band(radius-9.2,.84,aa)+band(star,7.6,aa),dial);
    gilt=lerp(gilt,inlay(radius-10,.144,aa)+inlay(radius-8.4,.108,aa)+
              inlay(star-7.6,.24,aa)+band(star,3.2,aa),dial);
    // A fine eight-point inlay continues along the smaller lanes.
    float2 lozenge=abs(frac(uv/3.0)-.5)*3.0;
    float fillet=abs(lozenge.x+lozenge.y-1.5)*.707107;
    float lining=inlay(fillet,.027,aa);
    float arms=max(lozenge.x,lozenge.y)+1.32*min(lozenge.x,lozenge.y);
    float rosette=inlay(arms-.30,.038,aa)+inlay(arms,.126,aa);
    float aisle=1-saturate(ceremonial+.85*dial);
    gilt+=aisle*(.86*lining+rosette);
    gilt+=ceremonial*(.53*inlay(fillet,.044,aa)+inlay(across-8.94,.112,aa));
    gilt=saturate(gilt)*(1-smoothstep(.32,1.15,aa));
    base=lerp(base,float3(.53,.518,.482)*(.64+.66*stain),.36);
    base=lerp(base,float3(.019,.067,.128)*(.7+.6*stain),saturate(ribbon));
    base=lerp(base,float3(1.25,.702,.139),gilt);
    Finish m;
    m.rgb=base*(.87+.22*wear)*(1-.16*chamfer-.47*seam);
    m.bump=.004*slab.z*detail-.008*chamfer-.005*seam+.003*gilt;
    m.sheen=.107+.69*gilt+.09*ribbon;
    return m;
}

// Piecewise planar noise for broken escarpments. Each field is tilted and
// displaced independently; the discontinuities never follow a height cycle.
float planes(float2 q) {
    float2 f=frac(q);
    float4 h=random4(int2(floor(q)));
    return h.x+dot(f,h.yz-h.xx)+min(f.x,f.y)*(h.x-h.y-h.z+h.w);
}
float rubble(float2 p,float grit,float aa) {
    float2 v=tilt(p)*float2(1.19,1.86);
    float a=planes(v+.46*grit);
    float b=planes(tilt(v)*1.91+23);
    float k=min(a+.22,b)+.32*grit;
    return smoothstep(.77,1.03,k)*(1-smoothstep(.12,.52,aa));
}

Finish Landscape(float3 p,float3 n,float bend,float2 relief,float path,float delta,float aa,float2 strata,out float leaves) {
    float2 xz=p.xz,ab=abs(xz);
    float2 q=tilt(xz)+p.y*float2(.16,.31);
    float drift=noise2(q*.0046+67)-.5;
    float massif=noise2(xz*.008+drift*2.7);
    float2 warp=float2(drift,massif-.5);
    float field=noise2(q*.026+warp*2.35);
    float fleck=noise2(tilt(q)*.13+float2(field,drift));
    float mottling=.42*field+.34*fleck+.24*massif;
    float grit=lerp(mineral(p*.72,n),.5,smoothstep(.55,2.4,aa));
    float sand=.5,chips=0;
    [branch] if (aa<.55) {
        sand=lerp(mineral(p*5.23,n),.5,smoothstep(.065,.55,aa));
        chips=rubble(xz+p.y*float2(.82,.31),grit,aa);
    }

    // Vegetation follows moisture and shelter. Keep the folds of a high
    // terrace green and warm the dry shoulders exposed to the setting sun.
    float steep=saturate(1-n.y);
    float facing=dot(n,sun.xyz);
    float hollow=clamp(.57*relief.x+.43*relief.y,-.65,.65);
    float shelter=saturate(.43+1.09*hollow+.19*bend-.42*(facing-.48));
    float tufts=noise2(tilt(xz)*float2(.32,.61)+float2(fleck,field)*2.6);
    tufts=lerp(tufts,.5,smoothstep(.72,3.1,aa));
    float wet=saturate(.63*shelter+.54*field+.24*fleck-.18+.27*drift);
    float dry=smoothstep(.46,.82,.73*massif+.36*tufts+.22*facing-.41*wet);
    float shadowMoss=smoothstep(.44,.79,wet+.23*(grit-.5));
    float lightGrass=smoothstep(.23,.79,.52*tufts+.3*fleck+.18*grit);
    float3 meadow=lerp(float3(.072,.128,.031),float3(.258,.316,.081),lightGrass);
    float3 moss=lerp(float3(.018,.054,.023),float3(.082,.158,.062),lightGrass);
    float garden=(1-smoothstep(642,959,ab.x))*(1-smoothstep(805,1241,ab.y));
    float3 green=lerp(meadow,moss,shadowMoss);
    green=lerp(green,lerp(float3(.181,.134,.040),float3(.393,.283,.089),tufts),dry*(.87-.67*garden));
    green*=lerp(float3(1,1,1),float3(.59,.92,1.36),garden);
    float blades=0;
    [branch] if (aa<.31) {
        float2 stalks=tilt(xz)*float2(7.4,2.13)+float2(1.46*tufts,.61*grit);
        blades=(planes(stalks)-.5)*(1-smoothstep(.036,.29,aa));
    }
    green*=.86+.24*grit+.28*blades+.12*tufts;

    // Broken beds cut across a second, steeper family of joints. Colour and
    // relief share the boundaries, with dark seams and a sun-bleached lip.
    float2 across=tilt(xz+35*warp);
    float dip=p.y+.13*xz.x-.077*xz.y+12*field+4*fleck;
    float beds=planes(float2(.022*across.x+.013*across.y,dip*.082)+warp);
    float joints=planes(tilt(across)*float2(.062,.036)+p.y*float2(.009,-.018)+.31*fleck);
    float fault=min(abs(beds-.46),.83*abs(joints-.53));
    float detail=1-smoothstep(.65,4.6,aa);
    float fracture=(1-smoothstep(.007,.066,fault))*(.39+.61*fleck)*detail;
    float lip=(1-smoothstep(.01,.071,abs(fault-.072)))*detail;
    float broken=saturate(.49*beds+.31*joints+.26*fleck+.14*grit-.1);
    float shelves=smoothstep(.41,.61,broken+.21*drift);
    float turf=garden*saturate(.52*wet+.55*mottling+.46*fleck+.24*tufts-.38);
    float exposed=smoothstep(.104,.36,steep+.22*(joints-.5)+.16*(fleck-.5)-.12*hollow-.438*turf);
    float talus=smoothstep(.057,.225,steep+.123*(massif-.5)+.069*bend-.441*turf)*(1-exposed);
    float3 slate=lerp(float3(.063,.062,.059),float3(.166,.153,.139),field);
    float3 honey=lerp(float3(.225,.146,.091),float3(.428,.344,.222),massif);
    float3 rock=lerp(slate,honey,shelves*(.76-.39*garden));
    rock*=lerp(float3(1,1,1),float3(.63,.78,.99),garden);
    rock*=.69+.38*grit+.21*fleck-.52*fracture+.17*lip;
    float mossEdge=shadowMoss*smoothstep(.46,.89,n.y)*smoothstep(.38,.7,tufts+.18*hollow);
    rock=lerp(rock,moss,saturate(.71*mossEdge+.79*turf*smoothstep(.11,.64,n.y)));
    float3 scree=lerp(float3(.159,.105,.064),float3(.345,.265,.163),mottling);
    scree*=.63+.55*grit+.66*chips+.13*fleck;
    float3 land=lerp(lerp(green,scree,talus),rock,exposed);
    // Only sheltered shelves of the highest peaks catch persistent snow.
    float snow=smoothstep(655,844,p.y+84*(field-.5)+62*(fleck-.5));
    snow*=smoothstep(.61,.91,n.y)*smoothstep(.3,.74,shelter+.38*tufts);
    land=lerp(land,float3(.61,.671,.731),.69*snow);

    // The plateau and the two courts are separate pieces of city fabric.
    // Beneath the high bridge the processional road gives way to old soil.
    float soft=max(aa,.018);
    float2 s=xz-float2(0,40);
    float edge=max(max(ab.x-840,abs(s.y)-820),ab.x+ab.y-1440);
    float ward=1-smoothstep(-27,18,edge+35*(mottling-.5));
    // The formal pads stop short of the broader site boundaries. Grow
    // weathered shoulders into the existing slopes without a hard rectangle.
    float decay=lerp(.14,.76,smoothstep(.27,.70,mottling+.21*(grit-.5)));
    float2 south=xz-float2(0,-1317);
    float platform=max(boxMask(south,float2(82,90),soft+4.2),
                       decay*boxMask(south,float2(96,96),soft+11));
    float palace=boxMask(xz-float2(0,480),float2(273,249),soft+4.1);
    float2 cloister=xz-float2(-470,160);
    float west=max(boxMask(cloister,float2(138,112),soft+4),
                   decay*boxMask(cloister,float2(146,149),soft+9));
    float east=boxMask(xz-float2(505,18),float2(122,99),soft+6);
    float court=max(max(platform,palace),max(west,.81*east));
    float spine=boxMask(xz-float2(ceremonialAxis(xz.y),-177),float2(14.5,1040),soft+.41);
    float below=1-smoothstep(-879,-852,xz.y);
    float avenue=spine*(1-below);
    float crossroad=boxMask(xz-float2(0,-230),float2(739,13),soft+.62);
    float oldRoad=spine*below;
    float wallRoad=boxMask(xz-float2(0,-790),float2(630,11),soft+1.4);
#ifdef CROWN_WATER_LAYERS
    // Non-city scenes have only their own paving mask. Never stamp the
    // ceremonial avenue or any palace courtyard into another landscape.
    if(civicPaving==0){avenue=0;crossroad=0;court=0;wallRoad=0;oldRoad=0;ward=0;}
#endif
    float formal=max(max(avenue,crossroad),max(court,wallRoad));
    float oldTown=smoothstep(.26,.81,path+.12*(grit-.5)+.13*drift)*smoothstep(.79,.979,n.y);
    float paved=saturate(max(formal,.96*oldTown))*(1-smoothstep(.136+.26*avenue,.328+.36*avenue,steep));
    float3 earth=lerp(float3(.091,.06,.04),float3(.292,.19,.112),mottling);
    float3 lane=lerp(earth,scree,.34+.23*fleck);
    land=lerp(land,lane,saturate(.55*oldTown+.04*ward+.43*oldRoad)*(1-exposed));
    paved*=1-.91*oldRoad*(1-crossroad);
    Finish finish;
    finish.rgb=land;
    finish.bump=0;
    finish.sheen=.024;
    [branch] if (paved>.001) {
        Finish stone=Paving(xz,aa,mottling,sand,court,avenue,crossroad);
        finish.rgb=lerp(land,stone.rgb,paved);
        float curb=band(path-.72,.105,.056)*oldTown*(1-formal);
        finish.rgb=lerp(finish.rgb,float3(.277,.229,.154)*(.58+.7*mottling),curb*paved*.87);
        finish.bump=stone.bump*paved;
        finish.sheen=lerp(.024,stone.sheen,paved);
    }

    // Negative deltas expose dark humus, ochre substrata, then bedrock.
    // Positive deltas cover the old paint and joints with paler loose spoil.
    float depth=max(-delta,0);
    // Broken edges are thin and intermittent. Retain the substrate in the
    // gaps instead of tinting everything touched by a passing soil front.
    float breakup=.40*fleck+.37*grit+.23*mottling;
    float stripped=delta<0?smoothstep(.042,.51,depth):
        smoothstep(.035+.18*breakup,.43+1.04*breakup,delta);
    float3 subsoil=lerp(earth*.64,float3(.352,.183,.085),smoothstep(.35,3.6,depth));
    subsoil*=.72+.47*grit+.28*fleck-.22*fracture;
    float3 raw=lerp(subsoil,rock*float3(1.27,.94,.74),smoothstep(4.1,12,depth+exposed*4.5));
    // The section through the bank follows world strata. A band at the
    // bottom of the pit stays on the rock as the surface evolves above it.
    float seamHeight=p.y+.079*xz.x-.053*xz.y+1.63*fleck+.72*grit;
    float bedding=.5+.5*cos(1.97*seamHeight+2.6*beds);
    float section=smoothstep(.78,3.6,depth)*smoothstep(.023,.27,steep)*detail;
    raw*=1+section*(.22*(bedding-.5)-.18*fracture);
    float crest=smoothstep(.63,4.6,delta);
    float3 loose=lerp(earth*1.23,scree*1.04,.47+.31*grit);
    loose=lerp(loose,lerp(float3(.297,.153,.069),float3(.485,.335,.168),breakup),
               crest*(.28+.41*smoothstep(.82,.99,n.y)));
    loose*=.87+.35*fleck-.25*fracture+.14*lip;
    float crumbled=saturate(chips*1.96+.19*grit+.19*max(0,bend));
    raw=lerp(raw,loose,crumbled*.68*(1-exposed));
    finish.rgb=lerp(finish.rgb,delta<0?raw:loose,stripped);
    finish.sheen=lerp(finish.sheen,.016,stripped);
    float natural=1-paved*(1-stripped);
    float stoneCover=saturate(exposed+talus+stripped);
    leaves=natural*(1-stoneCover)*(1-snow);
    float surfaceRise=.097*(grit-.5)+.092*chips+.16*lip-.27*fracture+.39*(beds-.5);
    float grassRise=.075*(tufts-.5)+.032*(grit-.5)+.025*blades;
    finish.bump=finish.bump*(1-stripped)+natural*lerp(grassRise,surfaceRise,stoneCover);
    finish.bump+=.06*section*(bedding-.5)+crest*(.2*(grit-.5)+.21*chips-.13*fracture);
    finish.bump+=.014*(sand-.5);
    // Keep the same grains, sunlight and erosion depth on both bank materials.
    float soilMask=(strata.x+strata.y)*natural*(1-smoothstep(.15,.85,delta));
#if defined(CROWN_SOAK)
    float3 soilTint=lerp(float3(.64,.43,.205),float3(.285,.165,.092),strata.y);
#else
    float3 soilTint=lerp(float3(.64,.43,.205),float3(.365,.098,.049),strata.y);
#endif
    soilTint*=.72+.37*grit+.23*fleck-.15*fracture*strata.y;
    finish.rgb=lerp(finish.rgb,soilTint*(1-.32*stripped),soilMask*(1-.36*stripped));
    leaves*=1-soilMask;
    finish.bump=lerp(finish.bump,.035*(sand-.5)+.065*(grit-.5)-.09*strata.y*fracture,soilMask);
    finish.rgb*=(.87+.23*sand+.084*(grit-.5)+.23*chips*natural*stoneCover);
    finish.rgb*=1-.19*saturate(1.64*bend);
    return finish;
}

#if defined(CROWN_FLIP)
// The four texels around one point of the shadow map in one read, each against
// its own depth of the plane (ShadowReceiverBilinearPCF does it one by one).
// `depths` are the stored ones, `plane` what the receiver has there.
void sunFour(float2 uv,uint k,float2 size,float z,float2 gradient,out float4 depths,out float4 plane,out float2 part){
    float2 at=uv*size-.5,base=floor(at);
    part=at-base;
    depths=sunMap.GatherRed(waterLinear,float3((base+1)/size,k)).wzxy;
    if(any(base<0)||any(base+1>=size))depths=1;
    float2 one=gradient/size;
    plane=z+dot(gradient,(base+.5)/size-uv)+float4(0,one.x,one.y,one.x+one.y);
}
float sunBilinear(float2 uv,uint k,float2 size,float z,float2 gradient){
    float4 depths,plane;float2 f;
    sunFour(uv,k,size,z,gradient,depths,plane,f);
    float4 lit=plane<=depths?1.:0.;
    return lerp(lerp(lit.x,lit.y,f.x),lerp(lit.z,lit.w,f.x),f.y);
}
#endif
float Shadow(float3 p,float3 dx,float3 dy,float depth) {
    uint count=uint(clamp(cascadeParams.x+.5,1,4));
    uint first=min(count-1,(uint)(depth>splits.x)+(uint)(depth>splits.y)+(uint)(depth>splits.z));
    uint k=first;
    float4 clip=float4(0,0,0,1);
    [loop] for (;k<count;++k) {
        clip=mul(lightVP[k],float4(p,1));
        if (clip.w>0 && all(abs(clip.xy)<clip.w) && clip.z>0 && clip.z<clip.w) break;
    }
    float visibility=1;
    bool valid=k<count && shadowParams.x>=.5;
    k=min(k,count-1);
    [branch] if (valid) {
        float3 ndc=clip.xyz/clip.w;
        float2 uv=ndc.xy*float2(.5,-.5)+.5;
        // Orthographic sun cascades have constant clip.w. Solve the
        // projected tangent plane once, before the signed texel comparisons.
        float3 tx=mul(lightVP[k],float4(dx,0)).xyz*float3(.5,-.5,1);
        float3 ty=mul(lightVP[k],float4(dy,0)).xyz*float3(.5,-.5,1);
        float3 plane=cross(tx,ty);
        float limit=max(max(dot(tx.xy,tx.xy),dot(ty.xy,ty.xy))*1.e-6,1.e-20);
        float2 gradient=-plane.xy*sign(plane.z)/max(abs(plane.z),limit);
        float z=ndc.z-shadowParams.y*max(1,cascadeParams.w);
        uint w,h,layers;
        sunMap.GetDimensions(w,h,layers);
        uint2 size=uint2(w,h);
#if defined(CROWN_FLIP)
        [branch]if(shadowParams.w<.5)visibility=sunBilinear(uv,k,size,z,gradient);
        else{
            float4 depths,plane4;float2 part;
            sunFour(uv,k,size,z,gradient,depths,plane4,part);
            float4 separation=plane4-depths,blocker=depths<1&&separation>0?1.:0.;
            float metres=.017455*dot(blocker,separation)/(max(1.e-6,length(lightVP[k][2].xyz))*max(1,dot(blocker,1)));
            float2 uvScale=.5*float2(length(lightVP[k][0].xyz),length(lightVP[k][1].xyz));
            float2 d=.707107*clamp(uvScale*metres,.65*shadowParams.z,4*shadowParams.z);
            visibility=0;
            [unroll]for(uint tap=0;tap<4;++tap){
                float2 o=(float2(tap&1,tap>>1)*2-1)*d;
                visibility+=.25*sunBilinear(uv+o,k,size,ShadowReceiverTapDepth(z,gradient,o),gradient);
            }
        }
#else
        if (shadowParams.w<.5) visibility=ShadowReceiverBilinearPCF(sunMap,uv,k,size,z,gradient);
        else {
            // The valley can fill the frame. Four blocker taps and four
            // filtered taps keep the ground's soft shadow cost bounded.
            float gap=0,weight=0;
            int2 base=int2(floor(uv*float2(size)-.5));
            [unroll] for (uint j=0;j<4;j++) {
                int2 texel=clamp(base+int2(j&1,j>>1),int2(0,0),int2(size)-1);
                float2 center=ShadowReceiverTexelUv(float2(texel),float2(size));
                float stored=sunMap.Load(int4(texel,k,0)).r;
                float separation=ShadowReceiverTapDepth(z,gradient,center-uv)-stored;
                float blocker=stored<1 && separation>0?1:0;
                gap+=blocker*separation;
                weight+=blocker;
            }
            float depthScale=max(1.e-6,length(lightVP[k][2].xyz));
            float2 uvScale=.5*float2(length(lightVP[k][0].xyz),length(lightVP[k][1].xyz));
            float metres=.017455*gap/(depthScale*max(1,weight));
            float2 spread=clamp(uvScale*metres,.65*shadowParams.z,4*shadowParams.z);
            visibility=0;
            [unroll] for (uint tap=0;tap<4;++tap) {
                float2 d=(float2(tap&1,tap>>1)*2-1)*(.707107*spread);
                visibility+=.25*ShadowReceiverBilinearPCF(sunMap,uv+d,k,size,ShadowReceiverTapDepth(z,gradient,d),gradient);
            }
        }
#endif
    }
    return visibility;
}

float3 LocalLights(float3 p,float3 n) {
    float3 color=0;
    uint count=lightParams.z<.5?0:(uint)clamp(lightParams.x+.5,0,16);
    [loop] for (uint i=0;i<count;++i) {
        float3 to=lightPos[i].xyz-p;
        float d2=dot(to,to);
        float r=max(.01,lightPos[i].w);
        if (d2>=r*r) continue;
        float cosine=saturate(dot(n,to)*rsqrt(max(.0001,d2)));
        float attenuation=saturate(1-d2/(r*r));
        color+=lightColor[i].rgb*(lightColor[i].w*cosine*attenuation*attenuation/max(.25,d2));
    }
    return color*lightParams.y;
}
float3 unit(float3 v) { return v*rsqrt(max(1.e-18,dot(v,v))); }
#if defined(CROWN_SOAK)
#include "crown_soak.hlsli"
#endif
float4 SurfacePS(Surface input):SV_Target {
    float3 p=input.p;
    float3 dx=ddx(p),dy=ddy(p);
    float aa=max(.003,.65*sqrt(max(dot(dx,dx),dot(dy,dy))));
    float3 smoothN=unit(float3(-input.slope.x,1,-input.slope.y));
    float3 face=unit(cross(dx,dy));
    if (face.y<0) face=-face;
    float cut=smoothstep(.05,1.2,-input.slope.w);
    float facets=.08+.29*(1-smoothN.y)+.39*cut;
    float change=input.slope.w;
#if defined(CROWN_SOAK)
    // Mud lies smooth, and it covers what was there with its own soil.
    float muddy=saturate(input.slip.z+3*input.soak.z);
    facets*=1-muddy;
    change=lerp(change,min(change,0),muddy);
#endif
    float3 n=unit(lerp(smoothN,face,facets));
    float leaves;
    Finish land=Landscape(p,n,input.slope.z,input.relief,input.paving,change,aa,input.strata,leaves);
#if defined(CROWN_SOAK)
    float soaked=SoakedSkin(p,input.soak,input.slip.xy,input.strata.y,length(input.slope.xy),aa,land);
#endif

    // Convert the relief in metres to a surface gradient, without any UV
    // tangents, then bound the contribution at silhouettes and material joins.
    float3 r1=cross(dy,n),r2=cross(n,dx);
    float det=dot(dx,r1);
    float3 g=(r1*ddx(land.bump)+r2*ddy(land.bump))*sign(det)/max(abs(det),1.e-8);
    float3 normal=unit(n-g*min(1,.53*rsqrt(max(1.e-6,dot(g,g)))));
    float3 l=unit(sun.xyz),v=unit(eye.xyz-p);
    float direct=saturate(dot(normal,l));
    float facing=saturate(dot(n,l));
    float bias=cascadeParams.z>0?cascadeParams.z*lerp(1.35,.42,facing):lerp(.014,.004,facing);
    float visibility=1;
    float3 cast=p+n*bias;
#if defined(CROWN_SOAK)
    cast.y-=min(0,input.slip.w); // the coarse ground casts, a hollow in the mud lies under it
#endif
    [branch] if (facing>.01) visibility=Shadow(cast,dx,dy,rcp(input.clip.w));
    float shade=lerp(1,visibility,saturate(sun.w));
    float indirect=lerp(1,max(.30,shade),.65*saturate(sun.w)*SunAmbientProxyWeight(n,l));
    float bowl=saturate(.84*input.relief.x+.77*input.relief.y+.22*input.slope.z);
    float3 sky=lerp(float3(.111,.128,.177),float3(.284,.322,.397),saturate(.12+.88*n.y));
    sky*=1-.59*bowl;
    float damp=saturate(-input.disturbed)*smoothstep(.35,.84,n.y);
#if defined(CROWN_SOAK)
    damp=max(damp,soaked);
#endif
    // Recessed mortar stays dark after the proud stones start drying.
    // Use the existing relief and sky, no extra reflection or texture pass.
    float film=saturate(damp+damp*(1-damp)*clamp(-72.*land.bump,-.58,.69));
    land.sheen=lerp(land.sheen,.94,.87*film);
    float3 diffuse=land.rgb*(.96-.54*film);
    float3 keyLight=float3(3.23,2.19,1.33);
    float3 color=diffuse*(sky*indirect+.31830989*(keyLight*direct*shade+LocalLights(p,normal)));
    float transmission=saturate(dot(-v,l));
    color+=leaves*shade*direct*(.052+.23*transmission*transmission)*float3(.71,.59,.128);
    float3 h=unit(l+v);
    float gloss=pow(saturate(dot(normal,h)),lerp(9,61,land.sheen));
    color+=lerp(float3(.019,.015,.011),float3(.46,.288,.096),land.sheen)*gloss*direct*shade;
    float grazing=1.-saturate(dot(normal,v));
    color+=sky*indirect*film*(.026+.88*grazing*grazing*grazing*grazing);
    if(waterFields==0xffffffffu){
        float3 soil=lerp(float3(.012,.15,.65),float3(1.34,.235,.012),smoothstep(.31,.69,input.disturbed));
        float2 relief=saturate(float2(-input.slope.w,input.slope.w)/2.5);
        float3 cutFill=lerp(float3(.014,.14,.52),float3(.83,.53,.039),saturate(relief.x*9));
        cutFill=lerp(cutFill,float3(1.5,.055,.008),relief.x);
        cutFill=lerp(cutFill,float3(.014,1.1,.41),sqrt(relief.y));
        soil=civicPaving==0?cutFill:soil;
        color=soil*(.51+.50*direct*shade+.12*normal.y)+color*.065;
    }
    return float4(max(0,color),1);
}

#ifdef CROWN_WATER_LAYERS
#include "crown_flood.hlsli"
#include "crown_falls.hlsli"
#if defined(CROWN_FLIP)
#include "crown_torn.hlsli"
#include "crown_mist.hlsli"
#include "crown_drape.hlsli"
#endif
#include "crown_spray.hlsli"
#if defined(CROWN_FLIP)
#include "crown_flip.hlsli"
#include "crown_film.hlsli"
#include "crown_froth.hlsli"
#endif
#else
// Legacy layout for existing binaries that still compile this shared file.
// AI_NAV_PHYSICS_WATER. The flood surface: opaque, silty water. A dry
// lattice point beside water takes its neighbours' level, so the plane runs
// on into the bank (or a wall) and the depth test cuts the shoreline.
struct Flood {
    float4 clip:SV_POSITION;
    float3 p:TEXCOORD0;
    float4 flow:TEXCOORD1;   // velocity xz, depth, slope of the surface
    float2 gradient:TEXCOORD2;
};
float surfaceAt(uint2 p,out float depth) {
    uint i=indexOf(p);
    depth=waterDepth(i);
    return waterBed(i)+depth;
}
// A dry lattice point beside water takes the highest wet neighbour's level,
// else it sinks well under the ground. On open ground the depth test cuts
// that plane at the bank. A point inside a structure is also pulled 45% of
// a column toward that neighbour, so the plane ends just inside the wall
// instead of running a whole column into the building.
float levelAt(uint2 p,out float2 pull) {
    pull=0;
    float d;
    float eta=surfaceAt(p,d);
    if (d>.01) return eta;
    uint i=indexOf(p);
    float best=live[i]-2,floorHere=waterBed(i);
    bool wall=floorHere>live[i]+.5;
    int2 q=int2(p);
    [unroll] for (uint k=0;k<4;++k) {
        int2 step=int2(k==0?1:k==1?-1:0,k==2?1:k==3?-1:0),o=q+step;
        if (any(o<0) || any(o>=int2(extent))) continue;
        float dn;
        float e=surfaceAt(uint2(o),dn);
        // Never above this point's own bed: a front running over lower
        // ground meets it at zero depth instead of standing up as a tooth.
        float level=min(e-.04,floorHere);
        if (dn>.01 && level>best) { best=level; pull=wall?.45*float2(step):0; }
    }
    return best;
}
float levelAt(uint2 p) { float2 unused; return levelAt(p,unused); }
Flood WaterVS(uint id:SV_VertexID,uint instance:SV_InstanceID) {
    uint2 p=vertexAt(id,instance),a=max(p,1u)-1u,b=min(p+1u,extent-1u);
    uint i=indexOf(p);
    float2 pull;
    float y=levelAt(p,pull);
    float west=levelAt(uint2(a.x,p.y)),east=levelAt(uint2(b.x,p.y));
    float north=levelAt(uint2(p.x,b.y)),south=levelAt(uint2(p.x,a.y));
    Flood o;
    o.p=pointAt(p,y)+float3(pull.x,0,pull.y)*pitch;
    o.clip=mul(VP,float4(o.p,1));
    o.gradient=float2(east-west,north-south)/(float2(b-a)*pitch);
    uint uf=(waterFields>>8)&255u,wf=(waterFields>>16)&255u;
    float u=.5*(waterField(uf,i)+waterField(uf,indexOf(a.x<p.x?uint2(a.x,p.y):p)));
    float w=.5*(waterField(wf,i)+waterField(wf,indexOf(a.y<p.y?uint2(p.x,a.y):p)));
    o.flow=float4(u,w,max(0,waterDepth(i)),length(o.gradient));
    return o;
}
float4 WaterPS(Flood input):SV_Target {
    float3 p=input.p;
    float3 dx=ddx(p),dy=ddy(p);
    float2 vel=input.flow.xy;
    float speed=length(vel),depth=input.flow.z;
    // Flow-map advection (two phases 2 s apart, crossfaded; Vlachos 2010):
    // the ripples move with the current but never shear into streaks.
    float t0=frac(clock*.25),t1=frac(clock*.25+.5);
    float wa=1-abs(2*t0-1);
    float2 o0=vel*(4*t0),o1=vel*(4*t1);
    float2 q=p.xz*.23;
    float n0=noise2(q-.23*o0)+.5*noise2(q*2.7+float2(17,5)-.62*o0);
    float n1=noise2(q-.23*o1+float2(41,13))+.5*noise2(q*2.7+float2(3,29)-.62*o1);
    // Anti-aliasing by the pixel footprint (metres): ripples fade where a
    // pixel covers more than ~1.5 m, the sun highlight widens with distance
    // and the foam lace keeps its fine detail only near the eye. Otherwise
    // ripples narrower than a pixel flash as white points.
    float aa=max(.003,.65*sqrt(max(dot(dx,dx),dot(dy,dy))));
    float detail=saturate(1-aa/1.5);
    float ripple=(lerp(n1,n0,wa)-.75)*(.10+.06*saturate(speed/6))*detail;
    float3 n=unit(float3(-input.gradient.x,1,-input.gradient.y));
    float3 r1=cross(dy,n),r2=cross(n,dx);
    float det=dot(dx,r1);
    float3 bump=(r1*ddx(ripple)+r2*ddy(ripple))*sign(det)/max(abs(det),1.e-8);
    n=unit(n-bump*min(1,.8*rsqrt(max(1.e-6,dot(bump,bump)))));
    float3 l=unit(sun.xyz),v=unit(eye.xyz-p);
    float facing=saturate(dot(n,l));
    float visibility=Shadow(p+float3(0,.05,0),dx,dy,rcp(input.clip.w));
    float shade=lerp(1,visibility,saturate(sun.w));
    // Silt-laden flood water: ochre in the thin sheet, olive-brown deep.
    float deep=saturate(depth/4);
    float3 body=lerp(float3(.34,.27,.17),float3(.11,.10,.065),deep);
    float3 sky=lerp(float3(.42,.47,.55),float3(.24,.32,.45),saturate(reflect(-v,n).y));
    float3 keyLight=float3(3.23,2.19,1.33);
    float3 lit=body*(sky*.75+.31830989*keyLight*facing*shade*.6);
    float fresnel=.02+.98*pow(1-saturate(dot(n,v)),5);
    float3 h=unit(l+v);
    float gloss=lerp(160,24,saturate(aa/.6));
    float3 color=lerp(lit,sky*.85,fresnel*.8)+keyLight*pow(saturate(dot(n,h)),gloss)*shade*(.45*(gloss+8)/168);
    // Foam only where water is fast, at a steep front, or racing thin.
    float churn=saturate((speed-4)/8)+.6*saturate((input.flow.w-.25)*2)+.5*saturate(1-depth/.25)*saturate((speed-1)/4);
    float lace=lerp(noise2(p.xz*.7-.7*o1+float2(9,2)),noise2(p.xz*.7-.7*o0),wa);
    float foam=.62*saturate(churn*lerp(.5,lerp(.5,smoothstep(.35,.9,lace),.7),detail)*1.1);
    color=lerp(color,float3(.78,.75,.68)*(.35+.65*shade)*(sky*.9+.2),foam);
    return float4(max(0,color),1);
}
#endif
#endif

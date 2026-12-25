// AI_NAV_PHYSICS_WATER. Triangulate around wet cells. Interior vertices
// are shared using the same connected samples in canonical order. Opposite
// sides of a dry wall or waterfall get separate vertices, including Y.
#include "../Physics/PhysicsWaterSurface.h"
#include "crown_water_lut.hlsli"
#if defined(CROWN_FLIP)
#include "physics_water_air.hlsli"
#endif
Texture2D<float4> opaqueImage:register(t5);
Texture2D<float> opaqueDepth:register(t6);
TextureCube<float4> skyProbe:register(t7);
ByteAddressBuffer dyeProbe:register(t10);
static const float3 sunColor=float3(3.23,2.19,1.33);
#if !defined(CROWN_FLIP)
SamplerState waterLinear:register(s0);
#endif
struct Flood {
    float4 clip:SV_POSITION;
    float3 p:TEXCOORD0;
    float4 flow:TEXCOORD1;  // velocity, liquid depth, suspended fines
    float3 slope:TEXCOORD2; // gradient and breaking foam
    float2 shore:TEXCOORD3; // wetness, signed depth above the live terrain
    float4 tumble:TEXCOORD4; // outward direction, drop and falling sheet
    float2 tracer:TEXCOORD6; // water concentration and recent impact
    float3 stream:TEXCOORD5; // unbent rim coordinate, time since leaving it
    nointerpolation uint roof:TEXCOORD7;
#if defined(CROWN_FLIP)
    float2 wave:TEXCOORD8;   // 1 where the base, and the stir of the current, may lift the vertex
#endif
};
uint readBits(uint field,uint i){return water.Load(4*(field*extent.x*extent.y+i));}
float2 fineSlope(int2 cell,bool roof){
    uint2 xy=uint2(clamp(cell,0,int2(extent)*8-1));
    uint i=indexOf(xy>>3u);
    uint ping=waterFields&1u;
    uint slot=(readBits(WAVE_MAP+ping,i)>>(roof?16u:0u))&65535u;
    if(slot==0u)return 0;
    uint n=extent.x*extent.y;
    if(water.Load(waveOwner(n,ping,slot-1u))!=(i|(roof?waterTileTop:0u)))return 0;
    uint offset=(slot-1u)*64u+(xy.x&7u)+8u*(xy.y&7u);
    return unpackValues(water.Load(waveNormal(n,offset)));
}
#if defined(CROWN_NEAR_WAVES)
// AI_NAV_WATER_POINT_LIGHTS. Forward lighting of the water surface by the
// same light list the ground takes (bolts, spell flashes): a diffuse share
// on the body colour and a glint with the sun lobe. dx11pbr loops all
// lights below four; clustered masks (PointLightClusterRenderer) take over
// only for larger lists, which the Crown city never reaches (at most six).
float3 waterLights(float3 p,float3 n,float3 v,float glow,float3 body){
    float3 color=0;
    uint count=lightParams.z<.5?0:(uint)clamp(lightParams.x+.5,0,16);
    [loop]for(uint i=0;i<count;++i){
        float3 to=lightPos[i].xyz-p;
        float d2=dot(to,to);
        float r=max(.01,lightPos[i].w);
        if(d2>=r*r)continue;
        float3 l=to*rsqrt(max(1.e-4,d2));
        float fall=saturate(1-d2/(r*r));
        float3 power=lightColor[i].rgb*(lightColor[i].w*fall*fall/max(.25,d2));
        color+=power*(body*saturate(dot(n,l))*.32+pow(saturate(dot(n,unit(l+v))),glow)*(2.4*(glow+8)/173));
    }
    return color*lightParams.y;
}
// AI_NAV_WATER_NEAR_WAVES: slopes of the 5 cm grid around the camera,
// fading out at the window edge and once a pixel covers several cells.
float nearHeight(int2 w,int2 o,uint ping){
    if(any(w<o)||any(w>=o+int(nearSide)))return 0;
    return unpackValues(water.Load(nearCell(extent.x*extent.y,ping,nearSlot(w)))).x;
}
float2 nearSlope(int2 w,int2 o,uint ping,float dx){
    return float2(nearHeight(w+int2(1,0),o,ping)-nearHeight(w-int2(1,0),o,ping),
                  nearHeight(w+int2(0,1),o,ping)-nearHeight(w-int2(0,1),o,ping))*(.5/dx);
}
float2 nearRipples(float2 pos,float footprint){
    uint4 head=water.Load4(nearBase(extent.x*extent.y));
#if defined(CROWN_FLIP)
    [branch]if(!head.x||water.Load(swellBase(extent.x*extent.y)))return 0; // all of it is in the base
#else
    if(!head.x)return 0;
#endif
    float dx=asfloat(head.w);
    if(footprint>3.*dx)return 0;
    int2 o=int2(asint(head.y),asint(head.z));
    float2 g=pos/dx-.5;
    int2 c=int2(floor(g));
    float2 t=g-floor(g);
    int edge=min(min(c.x-o.x,o.x+int(nearSide)-2-c.x),min(c.y-o.y,o.y+int(nearSide)-2-c.y));
    if(edge<1)return 0;
    uint ping=waterFields&1u;
    float2 a=lerp(nearSlope(c,o,ping,dx),nearSlope(c+int2(1,0),o,ping,dx),t.x);
    float2 b=lerp(nearSlope(c+int2(0,1),o,ping,dx),nearSlope(c+int2(1,1),o,ping,dx),t.x);
    return lerp(a,b,t.y)*smoothstep(1.,40.,float(edge))*(1-smoothstep(dx,3.*dx,footprint));
}
#endif
#if defined(CROWN_FLIP)
// AI_NAV_WATER_BASE: 1 where the one surface of the water holds, 0 where the
// coarse ripples of the far water take over (the last 5 m of its window).
float swellCover(float2 pos){
    uint4 head=water.Load4(swellBase(extent.x*extent.y));
    if(!head.x)return 0;
    float2 o=pos/asfloat(head.w)-float2(asint(head.y),asint(head.z));
    return smoothstep(8.,88.,min(min(o.x,o.y),float(swellSide)-max(o.x,o.y)));
}
// What swellShown holds, as a texture that repeats every 64 m like its store
// does (GpuSwell::Paint): height, foam, slope x and z, at five sizes.
Texture2D<float4> swellPicture:register(t16);
// Height, slope x and z, and foam, averaged over the footprint of a pixel.
float4 swellAt(float2 pos,float footprint){
    float cover=swellCover(pos);
    [branch]if(cover<=0)return 0;
    float dx=asfloat(water.Load(swellBase(extent.x*extent.y)+12u));
    float level=clamp(log2(max(1.e-4,footprint/dx))+.6,0.,float(swellLevels)-1.);
    return cover*swellPicture.SampleLevel(waterRepeat,pos/(dx*float(swellSide)),level).rbag;
}
#endif
#if defined(CROWN_FLIP)
float3 noiseSlope(float2 p){ // waterNoise and how it grows
    float2 c=floor(p),f=p-c,w=f*f*(3-2*f),d=6*f*(1-f);
    float4 q=waterDetail.GatherRed(waterRepeat,(c+1)*(1./CROWN_FLOW_TABLE_SIZE));
    float a=lerp(q.w,q.z,w.x),b=lerp(q.x,q.y,w.x);
    return float3(lerp(a,b,w.y),d.x*lerp(q.z-q.w,q.y-q.x,w.y),d.y*(b-a));
}
float noiseHere(float2 p){ // the same without a sampler, for the corners of the mesh
    float2 c=floor(p),f=p-c,w=f*f*(3-2*f);
    int2 a=int2(c)&(CROWN_FLOW_TABLE_SIZE-1),b=(a+1)&(CROWN_FLOW_TABLE_SIZE-1);
    return lerp(lerp(waterDetail.Load(int3(a,0)).r,waterDetail.Load(int3(b.x,a.y,0)).r,w.x),
                lerp(waterDetail.Load(int3(a.x,b.y,0)).r,waterDetail.Load(int3(b,0)).r,w.x),w.y);
}
// AI_NAV_WATER_RELIEF. The shape of falling water, fixed to the water: by the
// place on the edge where it left and the moment when it did. As it falls
// faster and faster the same lump gets longer, as it does in truth, and what
// left one after the other goes down one after the other. Ribs last for
// seconds, because the edge that parts them does not move; lumps as long as an
// eddy of their size takes to pass the edge. Each size is round on top with a
// sharp furrow around it, and turns over slowly while it falls.
// metres along the edge, seconds, height (m), turns per second
static const float4 drapeSizes[6]={float4(4.6,2.7,.85,.10),float4(2.1,1.2,.42,.22),float4(1.55,.17,.62,.45),float4(.70,.077,.30,.8),float4(.30,.033,.13,1.4),float4(.13,.0145,.055,2.2)};
static const float drapeTone[6]={.75,.55,.62,.45,.36,.26};
// How much there is of each size: ribs come within a few metres, lumps later.
float drapeGrown(uint k,float fell){return k<2u?saturate(.06+.24*fell):k==2u?smoothstep(.6,8.,fell):smoothstep(.2,4.5,fell);}
float2 drapeSpot(uint k,float2 at,float age,float way){
    float4 z=drapeSizes[k];
    return at/z.xy+float2(3.7,9.1)*k+way*(8.3+age*z.w*float2(.42,.30));
}
float drapeHigh(float2 at,float age,float fell){ // for the corners of the mesh
    float high=0;
    [unroll]for(uint k=0;k<4u;++k){
        float v=noiseHere(drapeSpot(k,at,age,1))+noiseHere(drapeSpot(k,at,age,-1))-1;
        high+=drapeSizes[k].z*drapeGrown(k,fell)*(sqrt(v*v+.012)-.26);
    }
    return high;
}
// Height, how it grows along the edge and with the moment, and how much it
// stands out for its size.
float4 drapeRelief(float2 at,float age,float fell,float2 pixel){
    float4 sum=0;
    [unroll]for(uint k=0;k<6u;++k){
        float4 z=drapeSizes[k];
        float seen=smoothstep(.75,.28,max(pixel.x/z.x,pixel.y/z.y))*drapeGrown(k,fell);
        float3 one=noiseSlope(drapeSpot(k,at,age,1)),two=noiseSlope(drapeSpot(k,at,age,-1));
        float v=one.x+two.x-1,round_=sqrt(v*v+.012);
        sum.xyz+=seen*z.z*float3(round_-.26,(v/round_)*(one.yz+two.yz)/z.xy);
        sum.w+=seen*drapeTone[k]*(round_-.26)*6.;
    }
    return sum;
}
float drapePlace(float2 from){return dot(from,float2(1.,.73));}
// A point of the falling surface (Drape in physics_nappe.hlsl).
struct Knot {float3 p,n;float rise,half_,inside;float2 from;float moment,age,far,silt,bulk,above,speed;};
Knot knotAt(uint a){
    uint4 x=water.Load4(a),y=water.Load4(a+16u),z=water.Load4(a+32u);
    Knot o;
    o.p=asfloat(x.xyz);o.rise=f16tof32(x.w&65535u);o.half_=f16tof32(x.w>>16u);
    o.n=float3(f16tof32(y.x&65535u),f16tof32(y.x>>16u),f16tof32(y.y&65535u));o.inside=f16tof32(y.y>>16u);
    o.from=asfloat(y.zw);o.moment=asfloat(z.x);o.age=f16tof32(z.y&65535u);o.far=f16tof32(z.y>>16u);
    o.silt=f16tof32(z.z&65535u)*(1./256.);o.bulk=f16tof32(z.z>>16u);o.above=f16tof32(z.w&65535u);o.speed=f16tof32(z.w>>16u);
    return o;
}
// AI_NAV_WATER_CURRENT. Water that runs is not smooth. The bed and the walls
// stir it, the stir comes up as boils and short steep waves, and it travels with
// the water: that is what shows that it runs. On photographs of rivers in
// flood and of water on its way to a fall there is no smooth square metre;
// here five metres of water went by at seven metres a second like poured
// jelly. How high: with the Froude number, the longest a few depths long, still
// water none. Real height of the corners of the mesh, and slope in the pixel.
// Returns height, slope x and z, and how much it is a crest.
static const float currentSizes[5]={7.,3.1,1.4,.62,.27};
// AI_NAV_WATER_SWIRL. Smooth noise from -1 to 1 and how it grows, ready made: a
// square of 128 cells, eight texels to a cell, drawn once (SwirlTablePS). One
// read for what took four and thirty lines, ten times in every pixel.
Texture2D<float4> swirlTable:register(t17);
static const float swirlCells=128,swirlTexels=8;
float4 SwirlTablePS(float4 position:SV_POSITION):SV_Target{
    float2 p=position.xy*(float(1u<<asuint(VP[0][0]))/swirlTexels),c=floor(p),f=p-c,w=f*f*(3-2*f),d=6*f*(1-f);
    float4 q;
    [unroll]for(uint k=0;k<4;++k)q[k]=2*random4((int2(c)+int2(k&1u,k>>1u))&int(swirlCells-1)).x-1;
    return float4(lerp(lerp(q.x,q.y,w.x),lerp(q.z,q.w,w.x),w.y),d.x*lerp(q.y-q.x,q.w-q.z,w.y),d.y*lerp(q.z-q.x,q.w-q.y,w.x),0);
}
float3 swirl(float2 p,float footprint){ // both in cells
    return swirlTable.SampleLevel(waterRepeat,p*(1./swirlCells),log2(max(1,footprint*swirlTexels))).xyz;
}
float currentStir(float2 flow,float depth){
    float fast=length(flow);
    return smoothstep(.7,3.5,fast)*min(1.4,fast*rsqrt(9.8*max(.2,depth)));
}
float4 currentAt(float2 pos,float2 flow,float depth,float footprint){
    float stir=currentStir(flow,depth);
    [branch]if(stir<.01)return 0;
    // It goes along for 1.25 s, two of them take turns, and not everywhere at once.
    float beat=clock*.8+.8*noiseHere(pos*.02+5.),t0=frac(beat),t1=frac(beat+.5),w=1-abs(2*t0-1),both=rsqrt(w*w+(1-w)*(1-w));
    float2 a=pos-flow*((t0-.5)*1.1)+floor(beat)*float2(7.31,3.17),
           b=pos-flow*((t1-.5)*1.1)+floor(beat+.5)*float2(5.23,8.41)+float2(31.7,12.9);
    float4 sum=0;
    [unroll]for(uint k=0;k<5u;++k){
        float size=currentSizes[k],seen=smoothstep(.55,.22,footprint/size)*smoothstep(3.6,1.6,size/max(.05,depth));
        [branch]if(seen<=0)continue;
        float3 v=(swirl(a/size+3.7*k,footprint/size)*w+swirl(b/size+9.1*k,footprint/size)*(1-w))*both;
        // Long ones are sharp on top like waves, short ones round like boils.
        float round_=sqrt(v.x*v.x+.03),way=k<2u?-1:1,high=.17*size*stir*seen;
        sum.xyz+=way*high*float3(round_-.38,(v.x/round_)*v.yz/size);
        sum.w+=seen*way*(round_-.38)*(k<3u?3.:1.5);
    }
    return sum;
}
// 1 beside a body that pushes the water, 0 from 2.5 m on.
float swellBeside(float2 pos){
    uint n=extent.x*extent.y;
    uint2 s=uint2(int2(floor(pos/asfloat(water.Load(swellBase(n)+12u)))))&(swellSide-1u);
    return f16tof32(water.Load(swellHull(n,s.x+swellSide*s.y))>>16u);
}
#endif
float2 surfaceRipples(float2 pos,bool roof,float footprint){
#if defined(CROWN_FLIP)
    float only=roof?1:1-swellCover(pos);
    [branch]if(footprint>.86||only<=0)return 0;
#else
    if(footprint>.86)return 0;
    const float only=1;
#endif
    float2 samplePos=(pos-origin)*(8./pitch)+3.5;
    int2 cell=int2(floor(samplePos));
    float2 t=frac(samplePos);
    float2 a=lerp(fineSlope(cell,roof),fineSlope(cell+int2(1,0),roof),t.x);
    float2 b=lerp(fineSlope(cell+int2(0,1),roof),fineSlope(cell+int2(1,1),roof),t.x);
    return lerp(a,b,t.y)*(1-smoothstep(.21,.86,footprint))*only;
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_SILT. Share of soil in the water. A thousandth is brown
// already and a slurry holds a third, so between two columns the logarithm is
// what changes evenly. Eddies break up the outline of a cloud in still water.
float siltAt(float2 xz,float speed2){
    float2 curl=float2(noise2(xz*.41+3.7),noise2(xz*.41+51.3))-.5;
    curl+=.45*(float2(noise2(xz*1.23+17.9),noise2(xz*1.23+83.1))-.5);
    float2 at=clamp((xz+2.6*curl*rcp(1+.12*speed2)-origin)/pitch,0,float2(extent)-1.001);
    uint k=indexOf(uint2(at));
    float2 t=frac(at),sum=0;
    [unroll]for(uint m=0;m<4;++m){
        uint j=k+(m&1u)+extent.x*(m>>1u);
        float d=waterDepth(j);
        float w=((m&1u)?t.x:1-t.x)*((m>>1u)?t.y:1-t.y)*(.0005+saturate(5*d));
        sum+=w*float2(log2(max(1.e-6,waterField(SILT+(waterFields&1u),j)/max(.03,d))),1);
    }
    return exp2(sum.x/sum.y);
}
// The same for water in parcels: soil over water of sixteen columns with a
// cubic spline. A column that the parcels cross may hold either without the
// other for a moment, so single columns must not show.
float siltAround(float2 xz){
    float2 at=clamp((xz-origin)/pitch,1,float2(extent)-3.001),t=frac(at),s=1-t;
    int2 k=int2(at);
    float4 wx=float4(s.x*s.x*s.x,4-3*t.x*t.x*(2-t.x),4-3*s.x*s.x*(2-s.x),t.x*t.x*t.x);
    float4 wz=float4(s.y*s.y*s.y,4-3*t.y*t.y*(2-t.y),4-3*s.y*s.y*(2-s.y),t.y*t.y*t.y);
    float2 sum=0;
    [unroll]for(int m=0;m<16;++m){
        uint j=indexOf(uint2(k+int2(m&3,m>>2)-1));
        sum+=wx[m&3]*wz[m>>2]*float2(waterField(SILT+(waterFields&1u),j),waterDepth(j));
    }
    return sum.x/max(.05*36,sum.y);
}
// AI_NAV_WATER_MUD. How far this is mud: 0 for all that is only dirty water. The
// rim of a tongue counts by the column that it comes from, or it would pass
// through every shade of a brown river on a hand's breadth.
float mudNear(float2 xz){
    float2 at=clamp((xz-origin)/pitch,0,float2(extent)-1.001),t=frac(at),sum=0;
    uint k=indexOf(uint2(at));
    // Three by three and in tongues: by four of them its edge was a row of squares.
    at=clamp(at+.55*(float2(noise2(xz*.43+3.1),noise2(xz*.43+51.7))-.5)+.24*(float2(noise2(xz*1.3+8.3),noise2(xz*1.3+27.9))-.5),1,float2(extent)-2.001);
    int2 c=int2(at+.5);t=at-float2(c);k=indexOf(uint2(c));
    float3 wx=float3(.5*(.5-t.x)*(.5-t.x),.75-t.x*t.x,.5*(.5+t.x)*(.5+t.x)),wz=float3(.5*(.5-t.y)*(.5-t.y),.75-t.y*t.y,.5*(.5+t.y)*(.5+t.y));
    [unroll]for(uint m=0;m<9;++m){
        uint j=k+(m%3u)-1u+extent.x*(m/3u)-extent.x;
        float d=waterDepth(j),w=wx[m%3u]*wz[m/3u]*(.0005+saturate(5*d));
        sum+=w*float2(d>.02?smoothstep(.42,.50,waterField(SILT+(waterFields&1u),j)/d):0,1);
    }
    // The front of a thick slurry is a rim, not a haze.
    return smoothstep(.25,.34,sum.x/sum.y+.12*(noise2(xz*2.3+17.)-.5)+.06*(noise2(tilt(xz)*6.7+5.)-.5));
}
// The face of a slurry: clods and folds that ride with it and
// stand where it stands. Height in metres.
float clods(float2 xz,float footprint){
    float h=.16*noise2(tilt(xz)*.55+9.1)+.075*noise2(xz*1.7+31.7);
    h+=.034*noise2(tilt(xz)*4.6+3.3)*(1-smoothstep(.05,.14,footprint));
    return h+.013*noise2(xz*13.+71.)*(1-smoothstep(.02,.05,footprint));
}
// The coarse part of it: crumbs that drift along just below the surface.
float suspended(float2 xz,float2 flow,float silt,float footprint){
    float load=smoothstep(.0015,.05,silt)*(1-smoothstep(.012,.045,footprint));
    [branch]if(load<=0)return 0;
    float cover=0;
    [unroll]for(uint k=0;k<2;++k){
        float phase=frac(clock*.8+.5*k);
        float2 q=(xz-flow*(phase-.5)*1.25)*lerp(6.3,8.1,float(k));
        float4 u=random4(int2(floor(q))+int(k)*977+int(clock*.8+.5*k)*131);
        float r=.05+.24*u.z*u.z*u.z,far=length(frac(q)-(.3+.4*u.xy));
        cover+=(u.w<.32*load?1:0)*(1-smoothstep(r*.7,r+7*footprint,far))*(1-abs(2*phase-1));
    }
    return .45*cover;
}
#endif
struct Weighted {
    float2 coordinate;
    float level,weight;
    float3 jet;  // outgoing velocity and vertical clearance
    float2 base; // weighted sill height and weight
    float4 flow;
    float3 slope;
    float2 tracer;
};
void contribute(inout Weighted v,uint i,uint bits,float2 xy,float2 activeAxes){
    [branch]if((bits&3u)==0)return;
    bool roof=(bits&2u)!=0;
    float d=roof?deckDepth(i):channelDepth(i);
    float phase=bankCover(readBits(SHORE_HISTORY,i),roof);
    d=max(d,bankFilm(phase));
    float y=waterField(roof?VIS_HIGH:VIS_LOW,i);
    uint uf=roof?TOP_U+(waterFields&1u):(waterFields>>8)&255u;
    uint wf=roof?TOP_W+(waterFields&1u):(waterFields>>16)&255u;
    float2 speed=float2(waterField(uf,i),waterField(wf,i));
    float c=waterField((roof?SILT_OVER:SILT)+(waterFields&1u),i)/max(.03,d);
    uint derivative=readBits(roof?SLOPE_HIGH:SLOPE_LOW,i);
    float2 grad=f16tof32(uint2(derivative&65535u,derivative>>16u));
    float strength=f16tof32((readBits(FOAM,i)>>(roof?16u:0u))&65535u);
    float w=max(.0001,max(phase,.58*smoothstep(.13,.7,d)));
    v.weight+=w;
    v.coordinate+=xy*w;
    v.level+=w*y;
    v.flow+=w*float4(clamp(speed,-28,28),d,c);
    v.slope+=w*float3(grad,strength);
    [branch]if(waterFields&dyeDebug){
        uint n=extent.x*extent.y;
        float mass=asfloat(dyeProbe.Load(dyeField(n,(waterFields&1u)+(roof?2u:0u),i)));
        uint hit=dyeProbe.Load(dyeField(n,4u,i));
        float h=roof?d:waterDepth(i);
        v.tracer+=w*float2(saturate(mass/max(1.e-7,h)),f16tof32((hit>>(roof?16u:0u))&65535u));
    }
    [branch]if(any(activeAxes)&&(roof||(readBits(SHEET_LINKS,i)&0x20000u))){
        float2 signDir=(1-2*xy)*activeAxes;
        uint2 packed=uint2(readBits(RIM_X,i),readBits(RIM_Z,i));
        packed=(packed>>uint2(signDir.x<0?16:0,signDir.y<0?16:0))&65535u;
        float2 rootV=float2(packed&255u)*(1./32.);
        float2 speed2=rootV*rootV*signDir;
        float2 drop=float2(packed>>8u)*abs(signDir)*.125;
        v.jet+=w*float3(speed2,max(drop.x,drop.y));
        v.base+=w*float2(roof?roadSurface(i):live[i],1);
    }
}
// AI_NAV_WATER_DEPTH. How far away a pixel is, in metres. In a pixel shader the
// fourth component of its position is that distance already. All water took its
// reciprocal, so every surface thought it was a hand's breadth from the lens:
// no shore ever got shallow, no card of spray ever faded into the wall behind
// it, and a building in front of the water was refracted in it. (Released
// executables compile the other line and keep their look.)
#if defined(CROWN_FLIP)
float viewZ(float4 position){return position.w;}
#else
float viewZ(float4 position){return rcp(position.w);}
#endif
// The surface may end halfway along a solid's control volume. A closed
// wall's actual 4x4 footprint determines the contact edge, not its top.
float edgeInset(uint mask,bool alongX,bool positive){
    uint columns=mask|(mask>>4u)|(mask>>8u)|(mask>>12u);
    uint rows=mask|(mask>>1u)|(mask>>2u)|(mask>>3u);
    uint bits1D=alongX?(columns&15u):((rows&1u)|((rows>>3u)&2u)|((rows>>6u)&4u)|((rows>>9u)&8u));
    return bits1D==0?0:.25*(positive?firstbitlow(bits1D):3-firstbithigh(bits1D));
}
float edgeAt(uint i,uint other,bool roof,bool alongX,bool positive){
    float signDir=positive?1:-1;
    float inset=0;
    if(roof){
        // A high ledge cannot borrow space from the air alongside it.
        inset=-signDir*edgeInset(readBits(UPPER_MASK,i)&65535u,alongX,!positive);
    }else{
        uint contact=readBits(CONTACT_MASK,other)&65535u;
        if(readBits(9u,other)==0&&contact)inset=signDir*edgeInset(contact,alongX,positive);
        else if(live[other]>live[i]+pitch){
            // Extend a deep pool to the actual hillside intersection,
            // keeping the water level constant, including during recession.
            float reach=(waterField(VIS_LOW,i)-live[i])/(live[other]-live[i]);
            inset=signDir*clamp(reach-.485,0.,.49);
        }
    }
    return inset;
}
// Every incident face uses the same reconstructed level, supporting
// height and takeoff velocity. This gives the same cross-section from
// either side of a corner, even while an edge becomes submerged.
void sideVertex(inout Flood o,int2 outward,uint row,float terrain,float inv,Weighted m){
    float2 velocity=m.jet.xy*inv;
    float speed=length(velocity);
    float head=m.base.y>0?m.base.x/m.base.y:terrain;
    float depth=max(.0,o.p.y-head);
    float below=m.jet.z*inv;
    float spilling=smoothstep(.035,.94,speed)*smoothstep(.025,.48,below);
    // Only turn the lip here. The airborne stream is the compacted
    // Lagrangian draw and has its own moving lower endpoint.
    float distance=depth+min(.18,below)*spilling;
    float travelTime=sqrt(2.*distance/9.81);
    float reach=min(.24*pitch,travelTime*speed*.31)*spilling;
    float2 direction=velocity/max(.001,speed);
    float t=.5*row;
    float travel=lerp(t,t*t,spilling);
    float down=distance*travel;
    o.stream=float3(o.p.xz,t*travelTime);
    float corrugation=sin(dot(o.p.xz,float2(.86,1.41))-clock*3.2+t*5.2);
    float undulation=sin(dot(o.p.xz,float2(1.35,-.68))+clock*2.1+t*7.4);
    o.p.xz+=direction*reach*t*(1+.051*corrugation+.027*undulation);
    o.p.y-=down+(row==2?.055:0);
    float2 margin=lerp(float2(outward),direction,spilling);
    o.tumble=float4(margin,down,0);
    o.shore.y=max(.035,o.shore.y);
    o.flow.z*=lerp(1.,.38,spilling*t);
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_JOINT. Does the falling surface begin at this face (Drape in
// physics_nappe.hlsl)? Then it has all of it, from the lake's edge down.
bool draped(uint i,uint side,uint up){
    uint key=((i<<2u)|side|(up?0u:0x04000000u))+1u,slot=randomBits(((i<<2u)|side)+1u),n=extent.x*extent.y;
    [loop]for(uint k=0;k<8u;++k){
        uint a=drapeHead(n,(slot+k)&(drapeFaces-1u));
        if(water.Load(a)==key)return (water.Load(a+8u)>>31u)!=0u;
    }
    return false;
}
#endif
// One vertex of the sheet of column xy, half a column from its middle. Whoever
// begins at the lake's edge (DrapeVS) asks here where that is.
Flood sheetVertex(int2 xy,uint i,uint up,int2 halfStep,int2 outward,uint row,uint strip){
    int2 lo=max(0,xy+min(0,halfStep)),hi=min(int2(extent)-1,xy+max(0,halfStep));
    int2 span=hi-lo;
    uint a=indexOf(lo),b=indexOf(int2(hi.x,lo.y)),c=indexOf(int2(lo.x,hi.y)),d=indexOf(hi);
    uint slot=(xy.x-lo.x)+2*(xy.y-lo.y);
    uint self=1u<<(slot*2u+up);
    uint link=readBits(SHEET_LINKS,a);
    uint ab=span.x?link&15u:0,ac=span.y?(link>>4)&15u:0;
    bool corner=span.x&&span.y;
    uint bd=corner?(readBits(SHEET_LINKS,b)>>4)&15u:0;
    uint cd=corner?readBits(SHEET_LINKS,c)&15u:0;
    uint set=ConnectedSheets(self,ab,ac,bd,cd);
    Weighted m=(Weighted)0;
#if defined(CROWN_FLIP)
    float2 gatherRim=float2(span);
#else
    float2 gatherRim=strip>=2u?float2(span):float2(0,0);
#endif
    contribute(m,a,set,float2(0,0),gatherRim);
    contribute(m,b,set>>2,float2(1,0),gatherRim);
    contribute(m,c,set>>4,float2(0,1),gatherRim);
    contribute(m,d,set>>6,float2(1,1),gatherRim);
    float inv=rcp(max(m.weight,.000001));
    float y=m.level*inv;
    float2 position=float2(span)*.5;
    uint count=countbits(set);
    // Full groups stay on the shared dual lattice. Round convex and
    // re-entrant shores in XZ only, preserving the extrapolated level.
    float2 delta=m.coordinate*inv-position;
    float2 shift=0;
    bool wall=false;
    if(corner&&count==3)shift=-delta*.74;
    if(count==1&&(span.x||span.y)){
        if(span.x)shift.x=edgeAt(i,halfStep.x<0?i-1:i+1,up!=0,true,halfStep.x>0);
        if(span.y)shift.y=edgeAt(i,halfStep.y<0?i-extent.x:i+extent.x,up!=0,false,halfStep.y>0);
        wall=any(abs(shift)>.001);
        if(!wall&&corner)shift=.23*delta;
    }
    if(count==2&&corner){
        // Both vertices along a wet face must use exactly the same offset.
        if((set&0x0fu)==0||(set&0xf0u)==0){
            bool north=(set&0x0fu)!=0;
            shift.y=.5*(edgeAt(north?a:c,north?c:a,(set&(north?2u:32u))!=0,false,north)
                       +edgeAt(north?b:d,north?d:b,(set&(north?8u:128u))!=0,false,north));
        }else{
            bool east=(set&0x33u)!=0;
            shift.x=.5*(edgeAt(east?a:b,east?b:a,(set&(east?2u:8u))!=0,true,east)
                       +edgeAt(east?c:d,east?d:c,(set&(east?32u:128u))!=0,true,east));
        }
        wall=any(abs(shift)>.001);
    }
    position+=clamp(shift,-.49,.49);
    float2 xz=origin+(float2(lo)+position)*pitch;
    // Same A-D diagonal as the actual terrain and collision query.
    float2 f=saturate(position);
    float bed=live[a]*(1-max(f.x,f.y))+live[d]*min(f.x,f.y)
             +live[b]*max(f.x-f.y,0)+live[c]*max(f.y-f.x,0);
    // Along a fully wet terrain triangle, preserve positive depth even
    // when the average level on the dual lattice is below the true A-D
    // diagonal. No dry or solid sample can prop up this correction.
    bool full=count==uint((span.x+1)*(span.y+1));
#if defined(CROWN_FLIP)
    float lifts=full&&(set&0xaau)==0&&strip<2u?1:0;
#endif
    if(full&&(set&0xaau)==0)y=max(y,bed+min(.18,m.flow.z*inv));
    Flood o=(Flood)0;
    o.p=float3(xz.x,y,xz.y);
    o.roof=up;
    o.flow=m.flow*inv;o.slope=m.slope*inv;o.tracer=m.tracer*inv;
    o.tumble=0;
#if defined(CROWN_FLIP)
    o.wave=float2(lifts,strip<2u||row==0u?1:0);
#endif
    float coverage=m.weight/float((span.x+1)*(span.y+1));
    // Shared endpoints of a real wall or a deep water front must survive
    // the same coverage test on the cap and its side.
    float filled=saturate(m.weight/float(max(count,1u)));
    float solidEdge=.43*smoothstep(.042,.20,o.flow.z);
    o.shore=float2(max(coverage,wall?.61*filled:solidEdge),y-bed);
    // At a nearly flat, floodable bank the open control face is already
    // half dry. Move the contour through it continuously as the next
    // sample fills. Never fade a deck, solid contact or vertical drop.
    [branch]if(!wall&&(set&0xaau)==0&&o.flow.z<.24&&coverage<.98){
        float relief=max(max(abs(live[a]-bed),abs(live[b]-bed)),max(abs(live[c]-bed),abs(live[d]-bed)));
        uint solids=readBits(CONTACT_MASK,a)|readBits(CONTACT_MASK,b)|
                    readBits(CONTACT_MASK,c)|readBits(CONTACT_MASK,d);
        float open=(solids&65535u)?0:1.-smoothstep(.04,.18,relief/pitch);
        float flat=open*(1.-smoothstep(.045,.24,o.flow.z));
        o.shore.x=lerp(o.shore.x,saturate(1.58*coverage-.58),flat);
    }
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_BRINK. A lake comes down before it falls: at the edge it is a
    // quarter lower than behind it, and leans outwards (Rouse 1936, .715 of the
    // critical depth). The depth field knows the most of that; without the rest
    // it ended as a slab with a straight rim. The same point starts the fall.
    [branch]if(!full&&m.base.y>0){
        float2 jet=m.jet.xy*inv;
        float leaves=smoothstep(.5,2.5,length(jet))*smoothstep(.6,3.,m.jet.z*inv);
        float low=.14*leaves*max(0,o.p.y-m.base.x/m.base.y);
        o.p.y-=low;o.shore.y-=low;
        o.slope.xy-=jet*rcp(max(.5,length(jet)))*(.45*leaves);
    }
#endif
    [branch]if(strip>=2u)sideVertex(o,outward,row,bed,inv,m);
    o.clip=mul(VP,float4(o.p,1));
    return o;
}
Flood WaterVS(uint id:SV_VertexID,uint instance:SV_InstanceID) {
    bool perimeter=id>=9u;
    uint entry=perimeter?2u*extent.x*extent.y-1u-instance:instance;
    uint ticket=tiles.Load(sheetHeader+4u*entry);
    uint i=ticket&sheetIndex,up=ticket>>31u;
    int2 xy=int2(i%extent.x,i/extent.x);
    uint strip=id/9u;
    uint local=id%9u;
    int2 halfStep=int2(local%3,local/3)-1;
    int2 outward=0;
    uint row=0;
    [branch]if(strip>=2u){
        uint side=strip-2u;
#if defined(CROWN_FLIP)
        bool closed=(ticket&(1u<<(24u+side)))==0||draped(i,side,up);
        // A film on a slope ends at the ground, not in a fall: its upright faces
        // looked out along the ridges of the two triangles as short white lines.
        [branch]if(!closed&&!up){
            int2 to=xy+(side==0?int2(1,0):side==1?int2(0,1):side==2?int2(-1,0):int2(0,-1));
            closed=waterDepth(i)<.20&&all(to>=0)&&all(to<int2(extent))&&abs(live[indexOf(uint2(to))]-live[i])<pitch;
        }
#else
        bool closed=(ticket&(1u<<(24u+side)))==0;
#endif
        [branch]if(closed){
            // All nine vertices coincide. No work on a connected face.
            Flood none=(Flood)0;
            none.clip=float4(0,0,0,1);
            return none;
        }
        outward=side==0?int2(1,0):side==1?int2(0,1):side==2?int2(-1,0):int2(0,-1);
        row=local/3;
        halfStep=outward+int2(-outward.y,outward.x)*halfStep.x;
    }
    return sheetVertex(xy,i,up,halfStep,outward,row,strip);
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_BASE in the geometry. The lattice of the sheet has a vertex
// every 1.5 m. Near the eye its triangles are split until an edge is one cell
// of the base (6.25 cm) or twelve pixels long, and every vertex is lifted by the
// waves themselves: crests stand against the light and hide what is behind.
float waveEdge(float3 p){return max(.0625,length(p-eye.xyz)*24*screen.y/length(VP[1].xyz));}
// Waves on thin water stay below it.
float2 waveLimit(float h,float depth){
    float q=rcp(1+abs(h)/max(.02,.45*depth));
    return float2(h*q,q*q);                // height, and what is left of the slope
}
// How far the surface stands above its calm level here, as the mesh shows it.
float waveRise(float3 p,float2 wave,float2 flow,float depth){
    float cell=waveEdge(p),h=0;
    [branch]if(wave.x>0)h+=wave.x*swellAt(p.xz,cell).x;
    [branch]if(wave.y>0)h+=wave.y*swellCover(p.xz)*currentAt(p.xz,flow,depth,cell).x;
    return waveLimit(h,depth).x;
}
struct WaveFactors {float edge[3]:SV_TessFactor;float inside:SV_InsideTessFactor;};
float waveSplit(Flood a,Flood b){
    float3 p=.5*(a.p+b.p);
    [branch]if(max(max(a.wave.x,b.wave.x),max(a.wave.y*currentStir(a.flow.xy,a.shore.y),b.wave.y*currentStir(b.flow.xy,b.shore.y)))<=0||swellCover(p.xz)<=0)return 1;
    return clamp(length(a.p.xz-b.p.xz)/waveEdge(p),1,32);
}
WaveFactors WavePatch(InputPatch<Flood,3> q){
    WaveFactors f;
    f.edge[0]=waveSplit(q[1],q[2]);f.edge[1]=waveSplit(q[2],q[0]);f.edge[2]=waveSplit(q[0],q[1]);
    f.inside=max(f.edge[0],max(f.edge[1],f.edge[2]));
    // Behind the eye or beside the picture: nothing to split.
    float4 a=q[0].clip,b=q[1].clip,c=q[2].clip;
    float3 w=float3(a.w,b.w,c.w)+1.5,x=float3(a.x,b.x,c.x),y=float3(a.y,b.y,c.y);
    if(all(w<0)||all(x>w)||all(x<-w)||all(y>w+1)||all(y<-w-1)){
        f.edge[0]=f.edge[1]=f.edge[2]=f.inside=1;
    }
    return f;
}
[domain("tri")][partitioning("fractional_even")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("WavePatch")]
Flood WaveHS(InputPatch<Flood,3> q,uint i:SV_OutputControlPointID){return q[i];}
// AI_NAV_WATER_CALM. The colour is laid in two goes: triangles with a corner
// that comes down, and all the others with a program that knows nothing of that.
WaveFactors waveSorted(InputPatch<Flood,3> q,bool falling){
    WaveFactors f;
    bool falls=max(q[0].tumble.z,max(q[1].tumble.z,q[2].tumble.z))>0;
    [branch]if(falls==falling)f=WavePatch(q);
    else f.edge[0]=f.edge[1]=f.edge[2]=f.inside=0;
    return f;
}
WaveFactors WavePatchCalm(InputPatch<Flood,3> q){return waveSorted(q,false);}
WaveFactors WavePatchFall(InputPatch<Flood,3> q){return waveSorted(q,true);}
[domain("tri")][partitioning("fractional_even")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("WavePatchCalm")]
Flood WaveCalmHS(InputPatch<Flood,3> q,uint i:SV_OutputControlPointID){return q[i];}
[domain("tri")][partitioning("fractional_even")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("WavePatchFall")]
Flood WaveFallHS(InputPatch<Flood,3> q,uint i:SV_OutputControlPointID){return q[i];}
// AI_NAV_WATER_ROUND. The depth field has a point every metre and a half, and the
// flat triangles between them show wherever the water bends. Each of their
// points knows its slope: what the three say of a place, weighed together, is
// a round surface through all of them (Boubekeur & Alexa 2008).
float roundRise(float3 a,float2 slopeA,float3 b,float2 slopeB,float3 c,float2 slopeC,float3 t,float3 p,float depth){
    float3 y=float3(a.y+dot(clamp(slopeA,-1.2,1.2),p.xz-a.xz),b.y+dot(clamp(slopeB,-1.2,1.2),p.xz-b.xz),c.y+dot(clamp(slopeC,-1.2,1.2),p.xz-c.xz));
    return .75*waveLimit(dot(t,y)-p.y,.7*depth).x;
}
[domain("tri")] Flood WaveDS(WaveFactors f,float3 t:SV_DomainLocation,const OutputPatch<Flood,3> q){
    Flood o;
    o.p=t.x*q[0].p+t.y*q[1].p+t.z*q[2].p;
    o.flow=t.x*q[0].flow+t.y*q[1].flow+t.z*q[2].flow;
    o.slope=t.x*q[0].slope+t.y*q[1].slope+t.z*q[2].slope;
    o.shore=t.x*q[0].shore+t.y*q[1].shore+t.z*q[2].shore;
    o.tumble=t.x*q[0].tumble+t.y*q[1].tumble+t.z*q[2].tumble;
    o.tracer=t.x*q[0].tracer+t.y*q[1].tracer+t.z*q[2].tracer;
    o.stream=t.x*q[0].stream+t.y*q[1].stream+t.z*q[2].stream;
    o.wave=t.x*q[0].wave+t.y*q[1].wave+t.z*q[2].wave;
    o.roof=q[0].roof;
    o.clip=t.x*q[0].clip+t.y*q[1].clip+t.z*q[2].clip;
    [branch]if(max(o.wave.x,o.wave.y)>0){
        float h=roundRise(q[0].p,q[0].slope.xy,q[1].p,q[1].slope.xy,q[2].p,q[2].slope.xy,t,o.p,o.shore.y)*o.wave.y;
        o.p.y+=h;o.shore.y+=h;
        h=waveRise(o.p,o.wave,o.flow.xy,o.shore.y);
        o.p.y+=h;o.shore.y+=h;
        o.clip=mul(VP,float4(o.p,1));
    }
    return o;
}
#endif
float linearZ(float z){return screen.w/min(-1.e-7,z-screen.z);}
float depthAt(float2 uv) {
    int2 texel=clamp(int2(uv/screen.xy),0,int2(round(1/screen.xy))-1);
    return linearZ(opaqueDepth.Load(int3(texel,0)));
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_CONTACT. The shade where solids meet, laid on the solids before
// any water is drawn. Done last, on the finished picture, it knew only the
// depth of the rock and traced its outlines on the white water in front of it.
// The same measure as contactShade in crown_canvas.hlsl.
float3 contactStep(int2 at,float3 ray,float2 grid,float z,int2 o){
    int2 last=int2(round(1/screen.xy))-1;
    float far=linearZ(opaqueDepth.Load(int3(clamp(at+o,0,last),0)));
    return ray*(far-z)+float3(grid*o*far,0);
}
float contactPart(float3 v,float3 n,float bias){
    float d2=dot(v,v),f=saturate(1-d2*.31);
    return max(0,dot(n,v)-bias)*rsqrt(.0004+d2)*f*f;
}
// AI_NAV_WATER_STAIN. Stone that the flood has touched: dark up to where the
// water stood, runs of drops down to there, specks above. Painted, not
// simulated: a formula of the place and of two heights per column.
float stainSpecks(float2 q,float amount,float px){
    float2 c=floor(q),f=frac(q);
    float4 u=random4(int2(c));
    float r=.10+.24*u.z*u.z;
    return u.w<amount?smoothstep(r+px,r-px,length((f-.5-.3*(u.xy-.5))*float2(1,.8))):0;
}
float3 stained(float3 p,float px){
    float2 g=(p.xz-origin)/pitch;
    int2 c=int2(floor(g+.5));
    if(any(c<1)||any(c>=int2(extent)-1))return 1;
    uint n=extent.x*extent.y;
    float3 sum=0;
    [loop]for(int k=0;k<9;++k){
        int2 q=c+int2(k%3,k/3)-1;
        float2 w=asfloat(water.Load2(stainAt(n,indexOf(q))));
        float2 d=g-q;
        if(w.x>0)sum+=float3(w-1024,1)*exp(-1.5*dot(d,d));
    }
    if(sum.z<.03)return 1;
    float high=sum.x/sum.z,top=max(high+.05,sum.y/sum.z);
    if(p.y>top+.1)return 1;
    // The ground has a wet edge of its own.
    float2 q2=clamp(g,0,float2(extent)-1.001),f=frac(q2);
    uint i=indexOf(uint2(q2));
    float bed=lerp(lerp(live[i],live[i+1],f.x),lerp(live[i+extent.x],live[i+extent.x+1],f.x),f.y);
    float solid=smoothstep(.3,.8,p.y-bed);
    if(solid<=0)return 1;
    float a=dot(p.xz,float2(.83,.56));
    // Stone draws it up a little: no wall is wet to a ruled line.
    float edge=high+.42*(noise2(float2(a*.9,3.7))-.4)+.24*(noise2(float2(a*4.3,9.1))-.5)+.09*(noise2(float2(a*13.,p.y*9.))-.5);
    float wet=smoothstep(.10,-.14,p.y-edge);
    float up=saturate((top-p.y)/max(.05,top-high));
    float column=a*2.6;
    float4 u=random4(int2(floor(column),71));
    float from=lerp(high,top,u.x*u.x),wide=.035+.10*u.y;
    float run=u.w<.62?smoothstep(wide+1.3*px,wide*.3,abs(frac(column)-.5-.25*(u.z-.5)-.05*sin(p.y*5+u.z*9)))*smoothstep(from+.04,from-.10,p.y)*(.45+.55*up):0;
    float dots=max(stainSpecks(float2(a,p.y)*6.5,.55*up*up,6.5*px),stainSpecks(float2(a,p.y)*13+3.1,.42*up,13*px));
    dots=lerp(dots,.18*up*up,smoothstep(.03,.10,px));
    wet=max(wet,max(.85*run,.8*dots))*solid;
    // A wet stone gives back less light, and of it more of the blue sky.
    return lerp(1,float3(.50,.52,.56),wet);
}
float4 ContactPS(float4 pos:SV_POSITION):SV_Target{
    int2 at=int2(pos.xy);
    float d=opaqueDepth.Load(int3(at,0)),z=linearZ(d);
    clip(d<1&&z<350?1:-1);
    float2 focal=float2(rcp(length(VP[0].xyz)),-rcp(length(VP[1].xyz))),grid=2*focal*screen.xy;
    float3 ray=float3((2*pos.xy*screen.xy-1)*focal,1);
    float3 east=contactStep(at,ray,grid,z,int2(1,0)),west=contactStep(at,ray,grid,z,int2(-1,0));
    float3 south=contactStep(at,ray,grid,z,int2(0,1)),north=contactStep(at,ray,grid,z,int2(0,-1));
    float3 dx=abs(east.z)<abs(west.z)?east:-west,dy=abs(south.z)<abs(north.z)?south:-north;
    float3 face=cross(dx,dy),n=face*rsqrt(max(dot(face,face),1e-16));
    float bias=.009+z*z*.00000058,radius=clamp(.96/(abs(grid.y)*z),2,16),sum=0;
    int r=int(round(radius)),k=max(1,int(round(.35*radius)));
    [unroll]for(int s=-1;s<=1;s+=2){
        sum+=contactPart(contactStep(at,ray,grid,z,int2(s*k,k)),n,bias)+contactPart(contactStep(at,ray,grid,z,int2(s*k,-k)),n,bias);
        sum+=contactPart(contactStep(at,ray,grid,z,int2(s*r,0)),n,bias)+contactPart(contactStep(at,ray,grid,z,int2(0,s*r)),n,bias);
    }
    float valid=1-smoothstep(.8,1.6,max(abs(dx.z),abs(dy.z)));
    float shade=1-min(.31,.135*sum)*valid*(1-smoothstep(195,350,z));
    // Ice marks itself with an alpha of 2 (crown_elements.hlsl): wet or dry, it is as light.
    float4 seen=opaqueImage.Load(int3(at,0));
    float bright=dot(seen.rgb,float3(.2126,.7152,.0722));
    float3 look=ray*z;
    float3 at3=eye.xyz+unit(VP[0].xyz)*look.x+unit(VP[1].xyz)*look.y+unit(VP[3].xyz)*look.z;
    return float4(lerp(shade,1,smoothstep(1,3,bright))*(seen.a>1.5?1:stained(at3,2*z*screen.y/length(VP[1].xyz))),1);
}
#endif
float edgeConfidence(float2 uv){
    float2 edge=min(uv,1-uv);
    return saturate(12*min(edge.x,edge.y));
}
float2 toUV(float4 h){return float2(.5,-.5)*h.xy/max(h.w,.001)+.5;}
// Short world-space rays against the opaque scene. Reject rays beyond
// the viewport and fade to the scene's prefiltered sky at grazing edges.
float3 reflection(float3 p,float3 n,float3 v,float rough,float eyeZ){
    float3 r=reflect(-v,n);
    float3 env=skyProbe.SampleLevel(waterLinear,r,rough*3.8+.32).rgb;
    float4 originClip=mul(VP,float4(p+n*max(.09,.00065*eyeZ),1));
    float4 direction=mul(VP,float4(r,0));
    float start=max(.28,eyeZ*.003);
    float previous=0,at=start,oldGap=-1;
#if defined(CROWN_FLIP)
    float2 aside=0;
    uint moves=0;
#else
    static const float2 aside=0;
#endif
    [loop]for(uint k=0;k<13;++k){
        float4 q=originClip+direction*at;
        float2 uv=toUV(q)+aside;
        if(q.w<=.04||any(uv<=.001)||any(uv>=.999))break;
        float gap=q.w-depthAt(uv);
        if(gap>0&&oldGap<0){
            float lo=previous,hi=at;
            [unroll]for(int j=0;j<4;++j){
                float t=.5*(lo+hi);
                float4 m=originClip+direction*t;
                if(m.w>depthAt(toUV(m)+aside))hi=t;else lo=t;
            }
            float4 found=originClip+direction*hi;
            uv=toUV(found)+aside;
            float sceneZ=depthAt(uv);
#if defined(CROWN_FLIP)
            // The ray went by behind something that stands in front of it.
            // What it meets is not on the screen: look past the side of that
            // thing, at the same height. The bright sky in its place hung as
            // a pale box below a ball over the pool.
            // A round thing is wider further up: then once more.
            [branch]if(found.w-sceneZ>.42+.025*hi&&moves<4u){
                float2 beside=0;
                [loop]for(uint s=2;s<22u&&!any(beside);++s){
                    float2 to=float2((s&1u)?-.012:.012,0)*float(s>>1u);
                    if((!moves||to.x*aside.x>0)&&depthAt(saturate(uv+to))>found.w)beside=to;
                }
                if(!any(beside))return env;
                aside+=beside+sign(beside.x)*float2(.008,0);++moves;
                oldGap=-1;previous=hi;at=at*1.51+start*.38;
                continue;
            }
#endif
            float confidence=edgeConfidence(uv)*saturate(1-abs(sceneZ-found.w)/(.42+.025*hi));
            confidence*=smoothstep(.1,.72,hi)*saturate(1-rough*.57);
            return lerp(env,opaqueImage.SampleLevel(waterLinear,uv,0).rgb,confidence);
        }
        oldGap=gap;previous=at;at=at*1.51+start*.38;
    }
    return env;
}

// Intersecting refracted wave families focus sunlight on the bottom.
// Compress the highlights in pixel space before applying water extinction.
float caustic(float2 xz,float seconds,float thickness,float turbidity,float aa){
#if defined(CROWN_FLIP)
    // Lines of light on the bed, as the short waves above gather them: a net of
    // hand to arm wide meshes, no two alike. The old one repeated every 2.7 m.
    float2 q=xz*1.25+.35*float2(sin(.9*xz.y+.6*seconds),sin(1.1*xz.x-.5*seconds));
    float net=min(abs(noiseHere(q+seconds*float2(.31,.22))+noiseHere(q*1.07+17.3-seconds*float2(.27,.35))-1),
                  abs(noiseHere(q.yx*1.31+41.9+seconds*float2(.37,-.29))+noiseHere(q*1.19+73.1-seconds*float2(.33,.21))-1));
    float thin=.05+min(.4,aa*1.1);
    return (1-smoothstep(0,thin,net))*(.055/thin)*saturate(1-aa*.8)*smoothstep(.09,.85,thickness)
        *exp(-thickness*(.16+1.4*turbidity))*(1-turbidity);
#endif
    float2 u=xz*.81;
    u+=float2(.24*sin(.75*u.y+seconds),.36*sin(.83*u.x-.78*seconds));
    float2 phase=float2(dot(u,float2(1.41,.72))-.91*seconds,dot(u,float2(-.62,1.28))+.77*seconds);
    float2 f=sin(phase)+.38*sin(phase.yx*1.93+float2(2.1,.73)*seconds);
    float ridge=min(abs(f.x),abs(f.y));
    float width=.076+min(.45,aa*.75);
    float focus=1-smoothstep(0,width,ridge);
    return focus*(.085/width)*saturate(1-aa*.64)*smoothstep(.09,.85,thickness)
        *exp(-thickness*(.16+1.4*turbidity))*(1-turbidity);
}
// The arrows show the local Eulerian velocity. Colour travels in the
// fluxes, independently of the texture coordinates or the camera.
float3 dyeSurface(Flood q,float footprint){
    float2 flow=q.flow.xy;
    float speed=length(flow);
    float2 dir=flow/max(.03,speed);
    float2 local=(frac((q.p.xz-origin)/(2*pitch)+.25)-.5)*2;
    float u=dot(local,dir),v=abs(dot(local,float2(dir.y,-dir.x)));
    float scale=.34+.54*saturate(speed/12.);
    float body=max(max(-u-scale,u-scale),v-.042);
    float head=max(abs(u+1.12*v-scale)-.068,v-.21);
    float feather=clamp(footprint/pitch,.009,.12);
    float arrow=(1-smoothstep(-feather,feather,min(head,body)))*smoothstep(.18,1.3,speed);
    float concentration=sqrt(saturate(q.tracer.x));
    float3 cold=lerp(float3(.008,.028,.073),float3(.01,.28,.43),saturate(speed/14.));
    float3 ink=lerp(float3(.98,.158,.004),float3(1.65,1.15,.048),concentration);
    float3 paint=lerp(cold,ink,saturate(2.4*concentration));
    paint=lerp(paint,float3(1.35,.035,.453),saturate(q.tracer.y*1.1));
    paint=lerp(paint,float3(.27,1.12,1.4),arrow*(1-smoothstep(.11,.38,footprint)));
    return paint;
}
struct WetPixel {float4 color:SV_Target0;float owner:SV_Target1;};
#if defined(CROWN_FLIP)
// Columns whose water is drawn as particles instead (AI_NAV_WATER_FLIP).
static float flipCover;                    // coverage and lit foam of the last WaterPS call
static float3 flipFoam;
static float3 flipThrough;static float flipClear;
static const float flipSeam=1.25;          // m, how far a splash looks for the rim behind it
// DX12_CROWN_FLIP_MAP=1 paints the rule onto the water: red wall, orange
// rise, yellow jump, violet fall, green bank, blue margin, grey too deep or
// too far. Red, violet, green and blue are the particles' own, the rest stays a depth field.
float3 borderMap(float3 color,float2 xz){
    uint n=extent.x*extent.y;
    uint show=water.Load(flipBase(n)+FLIP_SHOW)&65535u;
    [branch]if(!show)return color;
    [branch]if(show>1u){                   // the base alone: grey is level, 25 cm to white or black
        float4 w=swellAt(xz,.0625);
        return swellCover(xz)>0?lerp(saturate(.5+2*w.x).xxx,float3(1,.35,.05),.8*w.w)*.6:color;
    }
    float2 g=(xz-origin)/pitch+.5;
    int2 s=int2(floor(g));
    uint2 m=water.Load2(flipMap(n,s));
    if(m.x!=indexOf(uint2(s))+1u)return color;
    uint why=m.y&WHY_ANY,ring=(m.y>>4u)&15u;
    float3 paint=why&WHY_WALL?float3(.95,.10,.06):why&WHY_FALL?float3(.62,.12,.90):why&WHY_BANK?float3(.05,.75,.25):why&WHY_JUMP?float3(.95,.85,.05):why?float3(1,.45,.02):float3(.05,.30,1);
    if(why&&(m.y&0xc0000u))paint=.35;
    bool shown=why||ring<4u;
    float2 l=abs(frac(g)-.5);
    float edge=smoothstep(.47,.49,max(l.x,l.y));
    color=lerp(color,paint*.55,shown?.55:0);
    return lerp(color,float3(.9,.95,1)*.5,.5*edge);
}
bool particleColumn(int2 s,uint4 window){
    uint n=extent.x*extent.y;
    if(any(s<int2(window.xy))||any(s>=int2(window.xy)+int(window.z)))return false;
    return water.Load(flipColumn(n,flipSlot(s))+COL_OWNER)==indexOf(uint2(s))+1u;
}
// How much of the particle water shows: 1, or less while a column goes back
// to the depth field. Bilinear, so that no 3 m square fades on its own.
float particleShown(int2 s,uint4 window,float other){
    return particleColumn(s,window)?asfloat(water.Load(flipColumn(extent.x*extent.y,flipSlot(s))+COL_SHOWN)):other;
}
float particleFade(float2 xz){
    uint4 window=water.Load4(flipBase(extent.x*extent.y)+FLIP_WINDOW);
    float2 g=(xz-origin)/pitch;
    int2 s=int2(floor(g));
    float2 f=g-s;
    float own=particleShown(int2(floor(g+.5)),window,1.);
    return lerp(lerp(particleShown(s,window,own),particleShown(s+int2(1,0),window,own),f.x),
                lerp(particleShown(s+int2(0,1),window,own),particleShown(s+int2(1,1),window,own),f.x),f.y);
}
// AI_NAV_WATER_HANDOVER: how freely the particles move here, from 0 at the
// rim of the depth field to 1 at the cause (Seal). Bilinear; dry ground is
// no rim, so the share does not fall towards a bank.
float particleShare(float2 xz){
    uint n=extent.x*extent.y;
    uint4 window=water.Load4(flipBase(n)+FLIP_WINDOW);
    // Clamped: && evaluates both sides, and a root buffer has no bounds.
    float2 g=clamp((xz-origin)/pitch,0,float2(extent)-1.001);
    int2 c=int2(floor(g)),s=int2(floor(g+.5));
    float2 f=g-c;
    float own=particleColumn(s,window)?asfloat(water.Load(flipColumn(n,flipSlot(s))+COL_SHARE)):0,sum=0;
    [unroll]for(uint k=0;k<4u;++k){
        int2 o=int2(k&1u,k>>1u),q=c+o;
        float one=own;
        if(particleColumn(q,window))one=asfloat(water.Load(flipColumn(n,flipSlot(q))+COL_SHARE));
        else if(waterDepth(indexOf(uint2(q)))>=.05)one=0;
        sum+=one*(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y);
    }
    return sum;
}
// Metres from the nearest shallow-water column; negative inside one.
float particleRim(float2 xz){
    uint4 window=water.Load4(flipBase(extent.x*extent.y)+FLIP_WINDOW);
    float2 g=(xz-origin)/pitch+.5;
    int2 s=int2(floor(g));
    if(!particleColumn(s,window))return -1;
    float2 l=g-s;
    float d=9;
    if(!particleColumn(s+int2(1,0),window))d=min(d,pitch*(1-l.x));
    if(!particleColumn(s-int2(1,0),window))d=min(d,pitch*l.x);
    if(!particleColumn(s+int2(0,1),window))d=min(d,pitch*(1-l.y));
    if(!particleColumn(s-int2(0,1),window))d=min(d,pitch*l.y);
    return d;
}
// 0 on the line between the two kinds of columns, 1 in the middle of a column
// among its own: the bilinear share of particle columns, so the seam runs
// round corners and an isolated column is a blob. `torn` lets it wander, in a
// pattern that lies still while the water runs through.
float particleSeam(float2 xz,bool torn){
    uint4 window=water.Load4(flipBase(extent.x*extent.y)+FLIP_WINDOW);
    float2 g=(xz-origin)/pitch;
    int2 s=int2(floor(g));
    float2 f=g-s;
    float4 own=float4(particleColumn(s,window),particleColumn(s+int2(1,0),window),
                      particleColumn(s+int2(0,1),window),particleColumn(s+int2(1,1),window));
    float t=saturate(2*lerp(lerp(own.x,own.y,f.x),lerp(own.z,own.w,f.x),f.y)-1);
    [branch]if(torn&&t>0&&t<1){
        float n=.65*noise2(xz*.83+11.3)+.35*noise2(xz*2.1+4.9);
        t=saturate((t-.42*n)/.5);
    }
    return t*t*(3-2*t);
}
// The flood sheet leaves those columns out, up to the seam. Where the
// particles only follow the depth field it stays below them: they differ by
// centimetres, and a gap between them shows water and not the ground.
Texture2D<float> flipDepth:register(t8);   // view distance, 8192 = nothing
Texture2D<float4> flipMotion:register(t9); // (velocity xz, foam, 1) * thickness
static const float flipNone=8000.;
float3 rayAt(float2 ndc){ // one metre deep along the view axis
    return VP[3].xyz+ndc.x*VP[0].xyz/dot(VP[0].xyz,VP[0].xyz)+ndc.y*VP[1].xyz/dot(VP[1].xyz,VP[1].xyz);
}
// Do the particles hide this pixel altogether? Their surface may lie a hand
// lower. Seen at a slant the sheet had then made way for a point where they
// have faded out already, and a strip of dry street ran along the far rim.
// 0: no, 1: in part, 2: yes. A solid that stands in their water with none in
// front of it counts as well: they have been pushed below that line of sight.
uint particleCover(float2 pixel){
    float2 g=pixel*.5-.5;
    int2 c=int2(floor(g)),last=int2(ceil(.5/screen.xy))-1;
    float2 f=g-c;
    float4 d;
    [unroll]for(uint k=0;k<4u;++k)d[k]=flipDepth.Load(int3(clamp(c+int2(k&1u,k>>1u),0,last),0));
    float z=min(min(d.x,d.y),min(d.z,d.w));
    float2 uv=pixel*screen.xy;
    float3 ray=rayAt(float2(2*uv.x-1,1-2*uv.y));
    float3 solid=eye.xyz+ray*depthAt(uv);
    float2 at=clamp(floor((solid.xz-origin)/pitch+.5),0,float2(extent)-1);
    uint none=solid.y>live[indexOf(uint2(at))]+.3&&particleSeam(solid.xz,true)>=.999?2u:0u;
    if(z>=flipNone)return none;
    float cell=asfloat(water.Load(flipBase(extent.x*extent.y)+FLIP_WINDOW+16u));
    float4 own=float4(abs(d-z)<cell+.12*z)*float4((1-f.x)*(1-f.y),f.x*(1-f.y),(1-f.x)*f.y,f.x*f.y);
    float2 xz=eye.xz+ray.xz*z;
    int2 near=clamp(int2(pixel*.5),0,last);
    bool closed=flipMotion.Load(int3(near,0)).w<=0&&flipDepth.Load(int3(near,0))<flipNone;
    return dot(own,1)>.6&&(closed||flipMotion.SampleLevel(waterLinear,uv,0).w>.032)&&
        particleSeam(xz,true)>=.999&&particleFade(xz)>=.999?2u:max(1u,none);
}
WetPixel WaterPS(Flood input);
// AI_NAV_WATER_ONCE. Waves stand in front of waves, and a flooded bridge over a
// river: a point of the screen was shaded for each of them. So the depth of
// the sheet is laid first, with the same holes, and then only what is seen.
static bool holesOnly=false;
static bool beadWater=false;               // the caller is flipResolve: the surface of the parcels
static bool calmWater=false;               // no face that comes down: SheetCalmPS
// One question after the other: && asks all of them, and only a few pixels in
// a picture of the lake lie over a column of parcels at all.
bool underParcels(Flood input){
    [branch]if(input.roof!=0||dot(input.tumble.xy,input.tumble.xy)>=.0001)return false;
    uint4 window=water.Load4(flipBase(extent.x*extent.y)+FLIP_WINDOW);
    [branch]if(!particleColumn(int2(floor((input.p.xz-origin)/pitch+.5)),window))return false;
    // Under water that is about to go the sheet is there already.
    float cell=asfloat(water.Load(flipBase(extent.x*extent.y)+FLIP_WINDOW+16u));
    // Small cells follow a crater that the sheet would cover.
    [branch]if(particleShare(input.p.xz)<(cell<.2?.3:.75))return false;
    [branch]if(particleSeam(input.p.xz,true)<.999||particleFade(input.p.xz)<.999)return false;
    return particleCover(input.clip.xy)==2u;
}
WetPixel SheetPS(Flood input){
    if(underParcels(input))discard;
    return WaterPS(input);
}
// AI_NAV_WATER_CALM. The same for the triangles that have no falling face at
// any corner, nearly all of them (WavePatchCalm sorts them). What only a face
// that comes down needs took the registers of all the others, and half of the
// threads could not start.
WetPixel SheetCalmPS(Flood input){calmWater=true;return SheetPS(input);}
void SheetMaskPS(Flood input){holesOnly=true;SheetPS(input);}
#endif
#if defined(CROWN_NEAR_WAVES)
static const float bumpLimit=.6;
#else
static const float bumpLimit=.28;
#endif
#if defined(CROWN_FLIP)
float3 frothHeight(float2 at,float2 e1,float2 e2,float2 stream,float px);
float3 whiteWater(float3 p,float3 n,float dense);
float3 frothCut(float3 height,float cover,float px);
#endif
WetPixel WaterPS(Flood input){
    float3 p=input.p;
    float3 dx=ddx(p),dy=ddy(p);
    float footprint=max(.001,sqrt(max(dot(dx,dx),dot(dy,dy))));
    float2 uv=input.clip.xy*screen.xy;
    float eyeZ=viewZ(input.clip);
    float depth=depthAt(uv);
    float travel=length(eye.xyz-p);
    float gap=max(0,depth-eyeZ)*travel/max(.01,eyeZ);
    float layer=max(0,input.flow.z);
    // Preserve the simulation's relative wetness and also reject a
    // surface that lies underneath the actual terrain. These are distinct
    // quantities at a wet/dry boundary (Cornel et al., 2019, section 5).
    float cover=input.shore.x;
    // A shallow front thins before the end of its half-cell. Opaque
    // vertical sides remain joined to their caps in deep water.
    float shallows=1.-smoothstep(.057,.20,layer);
    float feather=clamp(.13+.087*shallows+.66*fwidth(cover),.13,.245);
    float margin=.287+.078*shallows;
    float edge=smoothstep(margin-feather,margin+feather,cover)*smoothstep(.001,.033,gap);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_RUNNEL. A hand's breadth of water on a steep face is no
    // surface that mirrors the sky; drawn as one it stood there as a pane of
    // grey glass, with the straight edges of its triangles. It gathers into
    // runnels, and between them is wet rock.
    [branch]if(input.roof==0u&&layer<.35&&dot(input.tumble.xy,input.tumble.xy)<.0001){
        float3 face=cross(dx,dy);
        float steep=1-abs(face.y)*rsqrt(max(1.e-20,dot(face,face)));   // .25: 41 degrees, .5: 60
        float film=smoothstep(.22,.46,steep)*smoothstep(.35,.12,layer);
        [branch]if(film>0){
            float s=dot(p.xz,float2(.79,.61)),aa=saturate(1.3-9*footprint);
            float broad=noise2(float2(s*1.1,p.y*.21+clock*.33));
            float thread=noise2(float2(s*5.3+2.1*broad,p.y*.62+clock*1.9));
            float fine=noise2(float2(s*15.+3.*thread,p.y*1.5+clock*4.1));
            float runs=smoothstep(.50,.74,.34*broad+.41*thread+.25*lerp(.5,fine,aa));
            edge*=lerp(1,.62*runs*(.55+.45*fine),film);
        }
    }
#endif
    clip(min(edge-.009,min(layer,input.shore.y)-.001));
#if defined(CROWN_FLIP)
    [branch]if(holesOnly)return (WetPixel)0;
#endif
    [branch]if(waterFields&dyeDebug){
        WetPixel tagged;
        tagged.color=float4(dyeSurface(input,footprint),1);tagged.owner=0;
        return tagged;
    }
    float3 v=unit(eye.xyz-p),light=unit(sun.xyz);
    float2 flow=input.flow.xy;
    float speed=length(flow);
    float2 dir=flow/max(.08,speed);
    // Advect detail with the solver. A short, overlapping pair of phases
    // limits stretching in high shear and replaces the old 2.3 m/s scroll.
    float2 tide=dir*min(18.,.88*speed)+float2(.10,.05);
#if defined(CROWN_FLIP)
    [branch]if(input.roof!=1u){
        float speed2=dot(input.flow.xy,input.flow.xy);
        // Parcels run ahead of the columns, and carry the mud that they left.
        [branch]if(beadWater){
            float share=particleShare(input.p.xz)*particleSeam(input.p.xz,false);
            float2 back=input.flow.xy*min(.6,5*rsqrt(max(.01,speed2)));
            float broad=max(siltAround(input.p.xz),siltAround(input.p.xz-back));
            [branch]if(share<.99)broad=exp2(lerp(log2(max(1.e-6,siltAt(input.p.xz,speed2))),log2(max(1.e-6,broad)),share));
            input.flow.w=broad;
        }else if(input.flow.w>1.e-7)input.flow.w=siltAt(input.p.xz,speed2); // clear all around: no cloud reaches here
    }
#endif
#if defined(CROWN_FLIP)
    if(calmWater)input.tumble=0;           // known when it is compiled
#endif
    float side=smoothstep(.0,.73,input.tumble.z);
    float2 normalXZ=input.tumble.xy;
    // Keep texture coordinates in metres along the gravity stream.
    // Mixing absolute world coordinates in the bend causes bright bands.
    float2 samplePos=p.xz;
#if defined(CROWN_NEAR_WAVES)
    // Patterns laid out in plan are drawn out into bars on the steep front of
    // a bore. A constant shear with the height gives such a face its own
    // length in the pattern and leaves a level sheet as it is.
    static const float2 upright=float2(.62,.62);
    samplePos+=upright*p.y;
#endif
    float fallNoise=.43,filaments=0;
#if defined(CROWN_FLIP)
    // A face of the lake that goes down has the shape and the air of any other
    // falling water (AI_NAV_WATER_RELIEF): one rule, whoever draws it.
    float4 shape=0;
    float shapeWhite=0,shapeMilk=0;
    float2 left=float2(drapePlace(input.stream.xy),clock-input.stream.z);
    float2 leftPixel=float2(length(float2(ddx(left.x),ddy(left.x))),length(float2(ddx(left.y),ddy(left.y))));
#endif
    // Threads and white come with the way that it has fallen for its flow, by the
    // same measure as in a fall (DrapePS). The face of a deep lake is still lake.
    float parted=1;
#if defined(CROWN_FLIP)
    parted=saturate(input.tumble.z*rcp(6*pow(max(.002,input.shore.y*speed),.32)));
#endif
#if defined(CROWN_FLIP)
    [branch]if(side>.01&&dot(normalXZ,normalXZ)>.0001){
        shape=drapeRelief(left,input.stream.z,input.tumble.z,leftPixel);
        float air=saturate((parted-.015)*(1./.42)),level=lerp(2.6,-2.4,pow(air,.7));
        // Only what goes over it: a step in a lake that the flow passes by is lake,
        // and stood there as a block of white marble.
        float over=smoothstep(.6,2.6,abs(dot(flow,normalXZ))*rsqrt(max(1.e-4,dot(normalXZ,normalXZ))));
        // A step that is lower than the water on it is deep is no fall either.
        over*=smoothstep(.5,1.4,input.tumble.z/max(.05,input.shore.y));
        shapeWhite=over*smoothstep(level-.9,level+.9,shape.w)*saturate(12*air);
        shapeMilk=over*.88*saturate(1.7*air);
    }
#else
    [branch]if(dot(normalXZ,normalXZ)>.0001){
        // Follow the arcing stream in launch coordinates. Anisotropic
        // detail accelerates with gravity and stays independent of yaw.
        float across=input.stream.x+input.stream.y;
        float t=input.stream.z-clock;
        float broad=noise2(float2(across*.81,t*1.03));
        float wobble=noise2(float2(across*1.82+.42*broad,t*2.36));
        float fine=noise2(float2(across*4.87+.69*wobble,t*3.4));
        float thread=noise2(float2(across*12.2+2.5*wobble,t*6.8+.72*fine));
        float aa=saturate(1-footprint*3.7);
        fallNoise=.34*broad+.24*wobble+.27*fine+.15*lerp(.5,thread,aa);
        filaments=smoothstep(.48,.67,.67*fallNoise+.33*lerp(fine,thread,aa))*parted;
        fallNoise=.5+(fallNoise-.5)*parted;
    }
#endif
    float phase=clock*1.42;
    float time0=frac(phase),time1=frac(phase+.5);
    float weight=1-abs(2*time0-1);
    float2 q0=samplePos-tide*((time0-.5)/1.42);
    float2 q1=samplePos-tide*((time1-.5)/1.42)+float2(9.24,37.53);
#if !defined(CROWN_FLIP)
    float n0=rippledHeight(q0),n1=rippledHeight(q1);
#endif
    float detail=1-smoothstep(.25,2.3,footprint);
    float chop=saturate(speed*.084);
#if defined(CROWN_FLIP)
    float ripple=0;
#else
    float ripple=(lerp(n1,n0,weight)-.81)*(.083+.063*chop)*detail;
#endif
    float froth=0,churned=0;
    float4 run=0;
    float2 wake=surfaceRipples(p.xz,input.roof!=0,footprint)*(1-side);
    float2 gradient=input.slope.xy+wake*1.65;
#if defined(CROWN_NEAR_WAVES)
    // Rings only bend the surface. The whitening below belongs to breaking
    // water; on a clear ring it turned every landing into a white disc.
    float2 rings=input.roof!=0?0:nearRipples(p.xz,footprint)*(1-side);
    gradient+=rings*2.2;
#if defined(CROWN_FLIP)
    // The particles have added the slope already (FlipResolvePS).
    [branch]if(input.roof!=1u){
        float4 swell=swellAt(p.xz,footprint)*(1-side);
        swell.yz*=waveLimit(swell.x,input.shore.y).y;
        if(input.roof==0u)gradient+=1.5*swell.yz; // as the other waves: a pixel sees more tilt than its mean
        rings+=.2*swell.yz;                // the same light as on every other wave
        froth=swell.w;
        // AI_NAV_WATER_CURRENT, and the air that its crests take in.
        run=currentAt(p.xz,flow,input.shore.y,footprint)*(1-side);
        run.yz*=waveLimit(run.x,input.shore.y).y;
        gradient+=run.yz;
        churned=airTaken(.11*speed)*(1-side);
        froth=max(froth,.8*churned*smoothstep(.35,1.7,run.w));
    }
    // The foam of the depth field is the same foam (AI_NAV_WATER_AIR). The particles
    // bring theirs in FlipResolvePS.
    if(!beadWater)froth=max(froth,.85*smoothstep(.06,.75,saturate(input.slope.z))*(1-side));
    // Where there is froth on top there are bubbles below it, and more widely: the
    // water between its threads is pale and green, not clear.
    churned=max(churned,.8*smoothstep(.1,1.,froth)*(1-side));
#endif
#else
    float2 rings=0;
#endif
    float3 n=unit(float3(-gradient.x,1,-gradient.y));
#if defined(CROWN_NEAR_WAVES)
    // Two drifting phases cross-fade in fast water; keep their joint energy.
    // Still water needs only one.
    float2 grain=0;
    float breeze=windShare(speed)*(1-side);
#if defined(CROWN_FLIP)
    // The wind does not stop where water runs. Without its ripples a flooded
    // bridge was a slab of clear jelly.
    breeze=lerp(.6,1.,windShare(speed))*(1-side);
#endif
    float lost=0,lost1;
    float2 px=dx.xz+upright*dx.y,py=dy.xz+upright*dy.y;
    [branch]if(breeze<.01)grain=0;
    else if(speed<.35)grain=breezeSlope(samplePos,px,py,clock,lost);
    else grain=(breezeSlope(q1,px,py,clock,lost1)*(1-weight)+breezeSlope(q0,px,py,clock,lost)*weight)
        *rsqrt(weight*weight+(1-weight)*(1-weight));
    grain*=breeze;
    // AI_NAV_WATER_GLITTER: mean square slope of all that is smaller than a
    // pixel: wind ripples, the waves of the grid once they are that small,
    // and the broken surface of a fast current.
    float facets=.0015+lost*breeze*breeze+.0006*smoothstep(.21,.86,footprint)+.014*smoothstep(.6,5.,speed)+.004*smoothstep(.000041,.00095,input.flow.w);
    ripple=0; // the exact slope is added below; only the falling sheet stays differenced
#endif
    ripple+=side*.19*(fallNoise-.5)*detail;
    float3 jetNormal=unit(float3(normalXZ.x+.22*(fallNoise-.5),.33+.41*(fallNoise-.5),normalXZ.y-.14*(fallNoise-.5)));
#if defined(CROWN_FLIP)
    [branch]if(side>.01){
        // The place grows along the edge, the moment upwards.
        float2 out2=unit(float3(normalXZ.x,1.e-4,normalXZ.y)).xz,edge2=float2(-out2.y,out2.x);
        edge2/=max(.3,abs(drapePlace(edge2)))*(drapePlace(edge2)<0?-1:1);
        float3 lean=shape.y*float3(edge2.x,0,edge2.y)+float3(0,shape.z/max(2.,sqrt(19.6*input.tumble.z)),0);
        jetNormal=unit(unit(float3(normalXZ.x,.33,normalXZ.y))-lean*min(1,1.5*rsqrt(max(1.e-6,dot(lean,lean)))));
    }
#endif
    n=unit(lerp(n,jetNormal,side*.88));
    float3 r1=cross(dy,n),r2=cross(n,dx);
    float det=dot(dx,r1);
    float3 bump=(r1*ddx(ripple)+r2*ddy(ripple))*sign(det)/max(abs(det),1.e-7);
#if defined(CROWN_NEAR_WAVES)
    bump+=float3(grain.x,0,grain.y);
#endif
    float3 calm=n;
    n=unit(n-bump*min(1,bumpLimit*rsqrt(max(1.e-6,dot(bump,bump)))));
#if defined(CROWN_FLIP)
    float slurry=0,relief=0;
    [branch]if(input.roof!=1u&&input.flow.w>.004)slurry=mudNear(input.p.xz)*smoothstep(.0015,.03,input.flow.w);
    [branch]if(slurry>0){
        float3 sum=0;
        float e=max(.05,.7*footprint);
        [unroll]for(uint k=0;k<2;++k){
            float phase=frac(clock*.35+.5*k),w=1-abs(2*phase-1);
            float2 q=p.xz-input.flow.xy*(phase-.5)*2.86;
            float a=clods(q,footprint);
            sum+=w*float3(a,clods(q+float2(e,0),footprint)-a,clods(q+float2(0,e),footprint)-a);
        }
        relief=slurry*(sum.x*4-.5);
        n=unit(n-float3(sum.y,0,sum.z)*(1.5*slurry/e));
        facets+=.05*slurry;
    }
#endif
    float facing=saturate(dot(n,light));
    float shade=lerp(1,Shadow(p+float3(0,.06,0),dx,dy,eyeZ),saturate(sun.w));
#if defined(CROWN_FLIP)
    float loadLog=log2(max(1.e-6,input.flow.w));
    float mud=smoothstep(-14.4,-7.8,loadLog); // a wide edge: it is seen by eye
#else
    float mud=smoothstep(.000041,.00095,input.flow.w);
#endif
    float thickness=min(gap,min(55.,max(.18,1.9*layer)));
    float3 eyeRay=p-v*min(20,gap);
#if defined(CROWN_FLIP)
    // Ripples smaller than a pixel tilt the mirror, but over metres of water
    // their bending averages out: all of it made saw teeth of every edge.
    float3 lens=unit(lerp(calm,n,.3));
    float2 bent=uv+float2(lens.x,-lens.z)*min(.035,.19*thickness/max(3,eyeZ));
#else
    float2 bent=uv+float2(n.x,-n.z)*min(.035,.19*thickness/max(3,eyeZ));
#endif
    float z=depthAt(bent);
    float2 sceneUV=lerp(uv,bent,edgeConfidence(bent)*smoothstep(.02,.43,z-eyeZ));
    float3 substrate=opaqueImage.SampleLevel(waterLinear,sceneUV,0).rgb;
    float3 absorb=lerp(float3(.31,.092,.058),float3(.72,1.07,1.54),mud);
#if defined(CROWN_FLIP)
    absorb*=1+45*slurry;                     // closed to the eye within a finger's breadth
#endif
    float3 transmit=exp(-absorb*thickness);
#if defined(CROWN_FLIP)
    // What lies on the bed is only worked out where one can see the bed.
    float bedSeen=max(transmit.x,max(transmit.y,transmit.z));
    float caustics=0;
    [branch]if(bedSeen*exp(-thickness*(.16+1.4*mud))*(1-mud)>.004)
        caustics=caustic(eyeRay.xz,clock,thickness,mud,footprint);
#else
    float caustics=caustic(eyeRay.xz,clock,thickness,mud,footprint);
#endif
#if defined(CROWN_FLIP)
    caustics*=1-saturate(1.5*currentStir(flow,input.shore.y)); // no lens holds still over a rough current
#endif
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_CAUSTIC. Every wave of the base is a lens: a crest gathers
    // the sun on the bed, a trough spreads it. Over a bed at depth D the light
    // is 1 / (1 + D (1 - 1/1.33) lap h). This is how rings are seen from above
    // in clear water. The table keeps only what is finer than the base.
    [branch]if(input.roof!=1u&&thickness<14&&mud<.9&&bedSeen>.02){
        float2 from=eyeRay.xz+light.xz*(max(0,p.y-eyeRay.y)/(1.33*max(.35,light.y)));
        float cover=swellCover(from);
        [branch]if(cover>0){
            float deep=max(0,p.y-eyeRay.y),e=max(.09,.045*deep+.5*footprint);
            float bend=(swellAt(from+float2(e,0),e).y-swellAt(from-float2(e,0),e).y
                       +swellAt(from+float2(0,e),e).z-swellAt(from-float2(0,e),e).z)/(2*e);
            float gather=1/max(.38,1+.25*deep*bend)-1;
            substrate*=1+cover*clamp(gather,-.6,1.6)*shade*(1-mud)*exp(-.12*deep)*.8;
            caustics*=lerp(1.,.3,cover);
        }
    }
#endif
    substrate*=1+caustics*sunColor*shade*.43;
    float3 tint=lerp(float3(.018,.182,.218),float3(.34,.167,.058),mud);
#if defined(CROWN_FLIP)
    // The same soil as beside it, wet.
    // As far as it hides what is below: a rim that was only half of it stood
    // around every tongue as a bright orange line.
    tint=lerp(tint,float3(.162,.092,.048)*(1+.9*relief),46*slurry/(1+45*slurry));
#endif
    float3 scatter=tint*(float3(.39,.50,.65)+.28*sunColor*facing*shade);
    float3 waterColor=substrate*transmit+scatter*(1-transmit);
#if defined(CROWN_FLIP)
    waterColor*=1-suspended(p.xz,input.flow.xy,input.flow.w,footprint);
    // Bubbles that a fast current carries: paler where they have just gone under.
    waterColor=lerp(waterColor,lerp(float3(.19,.47,.47),float3(.70,.55,.36),mud)*(float3(.35,.39,.44)+.24*sunColor*shade*facing),
        .27*churned*saturate(.6+.3*run.w)*(1-exp(-.6*thickness)));
#endif
    float rough=.13+.22*chop+.1*mud+.17*saturate(footprint);
    float grazing=1-saturate(dot(n,v)),g2=grazing*grazing;
#if defined(CROWN_NEAR_WAVES)
    // Mean reflectance of a rough surface (Bruneton et al. 2010): towards
    // the horizon a rippled sheet is a much weaker mirror than a flat one.
    float spread=sqrt(facets);
    float fresnel=.02+.98*pow(max(1.e-4,grazing),5*exp(-2.69*spread))/(1+22.7*facets/sqrt(spread));
    rough=saturate(1.6*spread+.05*mud);
#else
    float fresnel=.026+.974*(g2*g2*grazing);
#endif
#if defined(CROWN_FLIP)
    fresnel*=lerp(1.,.31,side);              // a face that comes down is rough: no mirror stands upright
    fresnel*=1-.82*slurry;                   // nor is one made of grit
#else
    fresnel*=lerp(1.,.31,side*parted);
#endif
    float3 refl;
    [branch]if(fresnel>.037&&side<.7&&eyeZ<430)
        refl=reflection(p,n,v,rough,eyeZ);
    else refl=skyProbe.SampleLevel(waterLinear,reflect(-v,n),rough*3.8+.32).rgb;
    float3 h=unit(light+v);
    float glow=lerp(165,34,saturate(rough*1.6));
    float3 color=lerp(waterColor,refl,min(.85,fresnel+.047));
    float wakeLight=dot(wake+rings,float2(.62,-.78));
    color*=clamp(1.+1.75*wakeLight,.57,1.41);
#if defined(CROWN_NEAR_WAVES)
    // Steep ripples are white where the water breaks. On a clear sheet that
    // runs down a slope they made pale plates of a metre or two.
    color+=float3(.21,.35,.38)*(smoothstep(.048,.32,length(wake))*(.54+.38*facing)*smoothstep(.03,.30,input.slope.z));
#else
    color+=float3(.21,.35,.38)*smoothstep(.048,.32,length(wake))*(.54+.38*facing);
#endif
#if defined(CROWN_NEAR_WAVES)
    glow=min(400,rcp(facets));
    float nh=saturate(dot(n,h)),nv=max(.04,dot(n,v)),nl=dot(n,light);
    [branch]if(nl>0&&nh>.3&&shade>.01){
        // The sun in the same surface: slope density at the half vector,
        // times Fresnel, over 4 cos^4 cos. Then in flashes, not as a glaze.
        float tilt2=(1-nh*nh)/(nh*nh),bell=exp(-.5*tilt2/facets);
        [branch]if(bell>.002){
            float mirror=1-saturate(dot(v,h));
            float lobe=bell/(6.2831853*facets)*(.02+.98*pow(mirror,5))
                /(4*nh*nh*nh*nh*nv*(1+slopeMask(nv,facets)+slopeMask(max(.04,nl),facets)));
            float size=sqrt(length(px)*length(py));
            color+=sunColor*(.75*shade*min(lobe,6.)*(1-side)*lerp(1.,glitter(samplePos,size,.06*bell,clock),.85));
        }
    }
#else
    color+=sunColor*pow(saturate(dot(n,h)),glow)*shade*(.30*(glow+8)/173);
#endif
#if defined(CROWN_NEAR_WAVES)
    [branch]if(lightParams.w>.5)color+=waterLights(p,n,v,glow,waterColor); // test build
#endif
    // Dissolve white water into fine connected filaments in compressed
    // regions. Translating clear water keeps its specular/sky reflection.
    float churn=saturate(input.slope.z);
    float shore=(1-smoothstep(.07,.48,gap))*smoothstep(1.5,7.,speed);
    float foam=0;
#if defined(CROWN_FLIP)
    churn=0;
#endif
    [branch]if(churn>.027||shore>.04){
        // Never rotate absolute map coordinates with a changing local
        // velocity. The induced derivative was proportional to distance
        // from the world origin and created stripes on otherwise flat water.
#if defined(CROWN_FLIP)
        float n0=rippledHeight(q0),n1=rippledHeight(q1);
#endif
        float warp=lerp(n1,n0,weight)-.82;
        float cells=lerp(noise2(.91*q1+1.18*warp),noise2(.91*q0+1.18*warp),weight);
        float drift=.71*cells+.44*warp;
        float fine=lerp(noise2(2.87*q1+drift),noise2(2.87*q0+drift),weight);
        float crest=smoothstep(.024,.8,churn);
        float lineWidth=.027+.056*crest;
        float edgeDist=abs(.62*cells+.23*fine+.15*warp-.404);
        float lace=(1-smoothstep(.24*lineWidth,lineWidth,edgeDist))*
            smoothstep(.24,.66,fine+.31*warp);
        foam=(.041+.42*lace)*crest+.135*shore*(.33+.67*lace);
        foam*=lerp(.43,1.,detail);
    }
#if defined(CROWN_FLIP)
    // The trail of a boat: dense at the stern, then patches, then threads.
    float lather=0;
    [branch]if(froth>.05){
        // It has a thickness, a few centimetres where it is dense: its lumps
        // have a sunny and a shady side, and its holes are dark.
        float px=.5*footprint,e=max(.025,.8*footprint);
        float3 body=frothHeight(p.xz,float2(e,0),float2(0,e),flow,px);
        float3 rise=frothCut(body,froth,px);
        lather=.90*rise.x;
        float2 lean=(.07*(.4+froth)/e)*(rise.yz-rise.x);
        n=unit(n-float3(lean.x,0,lean.y)*min(1,1.1*rsqrt(max(1.e-6,dot(lean,lean)))));
        facing=saturate(dot(n,light))*lerp(.6,1.,saturate(1.6*(body.x+froth-1)+.2));
        foam=max(foam,lather);
    }
#endif
    float streamFoam=.018*parted+.133*filaments+.046*parted*smoothstep(.45,.71,fallNoise);
#if defined(CROWN_FLIP)
    [branch]if(side>.01){
        float3 beaten=whiteWater(p,n,1)*lerp(.62,1.06,smoothstep(-1.5,1.3,shape.w))*lerp(1,float3(.92,.70,.44)*float3(1.19,1.07,1.04),mud);
        color=lerp(color,beaten*lerp(float3(.42,.76,.74),float3(.86,.80,.70),mud),side*shapeMilk);
        color=lerp(color,beaten,side*.96*shapeWhite);
    }
    foam*=1-side;
#else
    foam=lerp(foam,streamFoam,side);
#endif
    float3 foamColor=lerp(float3(.78,.94,.96),float3(.88,.72,.49),.67*mud);
#if defined(CROWN_FLIP)
    foamColor=lerp(foamColor,float3(.62,.44,.27),.85*smoothstep(-10.5,-4.5,loadLog)); // the froth of a mudflow is brown
#endif
#if defined(CROWN_FLIP)
    // Thick froth scatters the light through itself, as the nappe and the
    // spray beside it do: it is bright on its lee side and in half shade.
    flipFoam=foamColor*(float3(.33,.40,.46)+sunColor*((.02+.21*saturate(.42+.58*dot(n,light)))*lerp(.55,1.,shade)));
#endif
#if defined(CROWN_FLIP)
    foamColor=lerp(foamColor*(float3(.35,.39,.44)+.24*sunColor*shade*facing),flipFoam,saturate(lather/max(.01,foam)));
#else
    foamColor*=float3(.35,.39,.44)+.24*sunColor*shade*facing;
#endif
    color=lerp(color,foamColor,foam);
#if defined(CROWN_FLIP)
    // What comes through from behind, for water in the air: the picture this
    // was refracted from lacks the flood, so a splash over it showed the street.
    flipThrough=substrate*transmit*((1-min(.85,fresnel+.047))*(1-foam));
    flipClear=dot(transmit,1./3.)*(1-min(.85,fresnel+.047))*(1-foam);
    color=borderMap(color,input.p.xz);
    flipCover=edge;
    [branch]if(beadWater){                 // particles blend over the sheet
        WetPixel bead;
        bead.color=float4(max(0,color),1);bead.owner=0;
        return bead;
    }
#endif
    WetPixel o;
    o.color=float4(max(0,lerp(opaqueImage.Load(int3(input.clip.xy,0)).rgb,color,edge)),1);
    o.owner=0;
    return o;
}

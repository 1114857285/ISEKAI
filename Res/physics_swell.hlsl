// AI_NAV_WATER_BASE. The one surface of the water near the view. Whatever
// touches the water only pushes it: a hull, a stone, a shot, a drop, a fall,
// a blast, the wind. How the surface answers is written here, once.
//
// The shallow water equations move every wave at one speed, sqrt(g h), on
// cells of 3 m, and the parcels are too coarse and lose too much for waves to
// cross and interfere. After Jeschke & Wojtan, "Generalizing Shallow Water
// Simulations with Dispersive Surface Waves" (SIGGRAPH 2023): the depth field
// keeps the bulk of the flow, linear waves ride on it, w^2 = g k tanh(k d),
// advanced exactly in Fourier space (Tessendorf, eWave 2014). Long waves
// outrun short ones: one stone gives broad rings outside and ever finer ones
// inside, a boat gives its wedge, and all of them cross in the same field.
//
// 1024 x 1024 cells of 6.25 cm, 64 m, fixed in the world. The storage wraps
// like the transform does, so the window scrolls in place; a sponge along its
// edge keeps the waves from coming back in on the other side.
#include "../Physics/PhysicsWaterBed.h"
cbuffer Swell:register(b0){
    uint nx,nz;int ox,oz;               // shallow grid; first cell of the window
    int px,pz;uint flags,axis;          // the window before; 1 start afresh, 2 live, 4 sea water; bit 0 along z, bit 1 backwards
    float pitch,originX,originZ,dx;
    float dt,gravity,depth;uint hF;     // depth: of the calm water in view
    float gain,fade,most,breeze;        // share of the hydrostatic pressure, 1/s, highest wave (m), wind
    uint uF,wF,ping,serial;             // the current; which foam is new; frames
    float4 drop;                        // a single parcel that lands: x, z, volume, speed
    float peak;                         // wave number of the highest wind waves
};
StructuredBuffer<float> ground:register(t0);
ByteAddressBuffer solids:register(t2);
RWByteAddressBuffer state:register(u0);
#include "physics_water_fields.hlsli"
#include "physics_water_solids.hlsli"
#include "physics_water_air.hlsli"
static const int N=int(swellSide);
static const float tau=6.28318530718;
uint cells(){return nx*nz;}
static const float kickScale=4096.;
#include "physics_water_drip.hlsli"
uint at(int2 s){s=clamp(s,0,int2(nx,nz)-1);return uint(s.x)+nx*uint(s.y);}
float F(uint f,uint i){return asfloat(state.Load(4*(f*cells()+i)));}
uint slotOf(int2 s){s&=N-1;return uint(s.x)+swellSide*uint(s.y);}
// The store of the transform, in blocks of 4 x 4 (a line of the cache) made of
// blocks of 2 x 2 (the 32 bytes that the memory writes at once). Along a column
// of plain rows every value was a line of its own, and the two passes that go
// down took seven times as long as the two that go across.
uint workAt(uint2 s){
    uint2 b=s>>2u,o=s&3u;
    return swellWork(cells(),16u*(b.x+(swellSide>>2u)*b.y)+(o.x&1u)+2u*(o.y&1u)+2u*(o.x&2u)+4u*(o.y&2u));
}
uint calmAt(uint k){return swellBase(cells())+16u+4u*k;} // calm level around body k (Publish)
uint at4(float2 g,uint q){return at(int2(floor(g))+int2(q&1u,q>>1u));}
int2 worldCell(int2 s){int2 o=int2(ox,oz);return o+((s-o)&(N-1));}
// Calm level around a body: twelve columns that it does not reach.
float levelAround(float3 c,float wide){
    float2 g=(c.xz-float2(originX,originZ))/pitch;
    float reach=wide/pitch+1.5,sum=0,n=0;
    [loop]for(uint k=0;k<12;++k){
        float a=k*.5235988;
        uint i=at(int2(floor(g+reach*float2(cos(a),sin(a))+.5)));
        float h=F(hF,i);
        if(h<.1)continue;
        sum+=ground[i]+h;++n;
    }
    return n>0?sum/n:-1.e6;
}
// Height of the part of a body that stands in the water, over one point.
float drawn(Solid b,float2 xz,float level){
    float4 back=float4(-b.turn.xyz,b.turn.w);
    float3 r=turned(back,float3(xz.x-b.c.x,0,xz.y-b.c.z)),up=turned(back,float3(0,1,0));
    float lo,hi;
    [branch]if(b.kind==1u){
        float3 inv=1/(abs(up)<1.e-5?1.e-5:up),a=(-b.half-r)*inv,c=(b.half-r)*inv;
        float3 l=min(a,c),m=max(a,c);
        lo=max(l.x,max(l.y,l.z));hi=min(m.x,min(m.y,m.z));
    }else{
        float3 q=r/b.half,u=up/b.half;
        float a=dot(u,u),h=dot(q,u),root=h*h-a*(dot(q,q)-1);
        if(root<=0)return 0;
        root=sqrt(root);
        lo=(-h-root)/a;hi=(root-h)/a;
        if(b.kind==2u)hi=min(hi,(b.edge-r.y)/max(.05,up.y));
    }
    if(hi<=lo)return 0;
    float under=level-b.c.y-hi;             // it has gone under: felt less and less
    return max(0,min(hi,level-b.c.y)-lo)*exp(-1.6*max(0,under)/max(.2,min(b.half.x,b.half.z)));
}
uint scramble(uint x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);}
float chance(uint seed){return float(scramble(seed)&0xffffffu)*(1./16777216.);}
// Where air goes in, lumps of bubbles come up: a dozen on a cell that turns
// all white. The oldest make room.
void foamUp(float gain,int2 w,float over,uint seed){
    uint born=min(6u,uint(12*gain+chance(seed)));
    [loop]for(uint k=0;k<born;++k){
        uint slot;state.InterlockedAdd(frothBase(cells()),1u,slot);
        uint key=scramble(seed+977u*k+slot*31u);
        float2 xz=(float2(w)+float2(chance(key+1u),chance(key+2u)))*dx,v;
        // Single bubbles last .01 to 3 s on fresh water, much longer on the sea.
        float turn=tau*chance(key+3u),life=(flags&4u)?min(9.,.5-2.1*log(max(1.e-4,chance(key+4u)))):min(3.,.3-.8*log(max(1.e-4,chance(key+4u))));
        sincos(turn,v.y,v.x);
        uint a=frothLump(cells(),slot%frothCapacity);
        state.Store4(a,asuint(float4(xz,over,0)));
        state.Store4(a+16u,uint4(asuint(life),key,asuint(.35*chance(key+5u)*v)));
    }
}
// Everything that pushes, gathered on the grid: the kicks of this frame (rise
// in m/s, written by whoever hit the water) and the weight of the bodies. A
// body presses with the water that it keeps out, so the calm surface is that
// of the water with the body in it: h + hull, which is what is transformed.
// The block of 8 x 8 cells is half a metre wide. What its cells have in common
// is fetched once for all of them: the bodies that reach it, eight at most and
// nearly always none, and the shallow columns around it. Each cell for itself
// waited for sixteen reads, and the cores stood still nine tenths of the time.
groupshared uint near8[8];
groupshared float3 beds[9];            // depth and flow of 3 x 3 columns
[numthreads(8,8,1)] void Press(uint3 id:SV_DispatchThreadID,uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    // The window begins on a multiple of 16, so no block lies across its edge.
    int2 corner=worldCell(int2(8u*group.xy));
    int2 base=int2(floor(((float2(corner)+.5)*dx-float2(originX,originZ))/pitch));
    [branch]if(lane<9u){
        uint i=at(base+int2(lane%3u,lane/3u));
        beds[lane]=float3(F(hF,i),F(uF,i),F(wF,i));
    }
    [branch]if(lane<8u){
        uint reaches=0;
        [branch]if(lane<solidCount()){
            Solid b=solidAt(lane);
            float reach=max(b.half.x,max(b.half.y,b.half.z))+2.5+6*dx;
            float2 off=(float2(corner)+4)*dx-b.c.xz;
            reaches=b.kind<3u&&dot(off,off)<reach*reach?1u<<lane:0u;
        }
        near8[lane]=reaches;
    }
    GroupMemoryBarrierWithGroupSync();
    int2 s=int2(id.xy),w=corner+int2(id.xy&7u);
    uint n=cells(),c=slotOf(s);
    int2 was=w-int2(px,pz);
    bool fresh=(flags&1u)||any(was<0)||any(was>=N);
    float2 wave=(flags&1u)?0:asfloat(state.Load2(swellWave(n,c)));
    float kick=int(state.Load(swellKick(n,c)))*(1./4096.);
    uint white=state.Load(swellFroth(n,c));
    float2 xz=(float2(w)+.5)*dx,g=(xz-float2(originX,originZ))/pitch;
    int2 a=int2(floor(g));
    float2 t=g-a,drift=0;
    float wet=0;
    [unroll]for(uint q=0;q<4;++q){
        int2 o=a-base+int2(q&1u,q>>1u);
        float3 bed=beds[o.x+3*o.y];
        float part=((q&1u)?t.x:1-t.x)*((q>>1u)?t.y:1-t.y)*saturate(bed.x*4);
        wet+=part;drift+=part*bed.yz;
    }
    drift/=max(.05,wet);
    // The foam drifts with the current, and goes as fast as the water is clean.
    int2 from=int2(floor(frac(float(serial)*float2(.7548777,.5698403))+drift*dt/dx));
    int2 back=w-from;
    int2 kept=back-int2(px,pz);
    float foam=(flags&1u)||any(kept<0)||any(kept>=N)?0:asfloat(state.Load(swellFoam(n,ping^1u,slotOf(back))));
    // Ground that the window has just come to. The sea in the store goes on
    // across its edge as in the transform, so it stays: only what stands out of
    // it is taken down. A flat patch had a step all along that edge, which
    // broke, and left white bricks in the middle of a calm lake.
    if(fresh)wave*=rcp(1+wave.x*wave.x*60.+wave.y*wave.y*5.);
    // The sponge, and dry ground: a wave that runs up a bank is gone.
    int2 far=min(w-int2(ox,oz),int2(ox,oz)+N-1-w);
    float e=saturate(1-min(far.x,far.y)*dx*(1./6.));
    wave*=exp(-dt*(6*e*e+12*(1-wet)));
    float hull=0,beside=0;              // beside: 1 at the skin of a body, 0 at 2.5 m
    [loop]for(uint left=near8[0]|near8[1]|near8[2]|near8[3]|near8[4]|near8[5]|near8[6]|near8[7];left;left&=left-1u){
        uint k=firstbitlow(left);
        Solid b=solidAt(k);
        float wide=max(b.half.x,max(b.half.y,b.half.z));
        float2 off=xz-b.c.xz;
        if(dot(off,off)>(wide+2.5)*(wide+2.5))continue;
        float3 r=turned(float4(-b.turn.xyz,b.turn.w),float3(off.x,0,off.y));
        float out1=length(r.xz/b.half.xz);
        beside=max(beside,smoothstep(2.5,.4,length(off)*(1-rcp(max(1,out1)))));
        if(dot(off,off)>wide*wide)continue;
        hull=max(hull,drawn(b,xz,asfloat(state.Load(calmAt(k)))));
    }
    hull*=gain;
    wave.y+=clamp(kick,-6,6)*wet;
    foam*=exp(-dt*(airLost(foam,(flags&4u)!=0)+4*(1-wet)+4*e*e));
    // White water that parcels carry on the surface (Blend), and dense showers
    // that come down (land). A kick alone makes a wave, not foam: that was how
    // every drop that fell back left a white spot on calm water.
    float froth=(white>>16u)*(1./255.),old=foam;
    foam=max(foam,froth);
    // Under a source the foam is as white as it gets; bubbles keep coming up.
    float gain=max(foam-old,froth>.2?.55*dt*froth:0);
    if(gain>0&&foam>.08)foamUp(gain,w,white?(white&65535u)*(1./8192.)-4:0,c*2u+serial*0x01000193u);
    if(kick!=0)state.Store(swellKick(n,c),0);
    state.Store(swellFoam(n,ping,c),asuint(foam));
    state.Store(swellHull(n,c),f32tof16(hull)|(f32tof16(beside)<<16u));
    hull=f16tof32(f32tof16(hull));      // Rise takes off the same
    state.Store2(workAt(id.xy),asuint(wave+float2(hull,0)));
}
// 1024 points along a row or a column, five passes of radix four, each in the
// place it was read from (Gentleman & Sande): what comes out stands in the
// order of the digits read backwards. Two rows at once, and written by squares
// of 2 x 2: what costs is a write that fills less than 32 bytes.
static const uint ROWS=2u;             // GpuSwell::kRows
groupshared float2 ga[1024*ROWS];
float2 times(float2 a,float2 b){return float2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x);}
void butterfly(inout float2 v[4],uint j,uint span,float side){
    float2 p=v[0]+v[2],q=v[0]-v[2],m=v[1]+v[3],k=side*float2(v[3].y-v[1].y,v[1].x-v[3].x),w;
    v[0]=p+m;v[1]=q+k;v[2]=p-m;v[3]=q-k;
    [branch]if(span>1u){
        sincos(side*tau*float(j)/float(4u*span),w.y,w.x);
        float2 w2=times(w,w);
        v[1]=times(v[1],w);v[2]=times(v[2],w2);v[3]=times(v[3],times(w,w2));
    }
}
void turn(uint first,uint b,uint span,float side){
    uint j=b%span,o=first+(b/span)*4u*span+j,r;
    float2 v[4];
    [unroll]for(r=0;r<4;++r)v[r]=ga[o+r*span];
    butterfly(v,j,span,side);
    [unroll]for(r=0;r<4;++r)ga[o+r*span]=v[r];
}
[numthreads(256,1,1)] void Transform(uint3 group:SV_GroupID,uint b:SV_GroupIndex){
    uint row=ROWS*group.x,r,z;
    bool down=(axis&1u)!=0;
    float side=(axis&2u)?1:-1;
    float2 x[ROWS][4],v[4];
    [unroll]for(z=0;z<ROWS;++z)[unroll]for(r=0;r<4;++r){uint i=b+256u*r;x[z][r]=asfloat(state.Load2(workAt(down?uint2(row+z,i):uint2(i,row+z))));}
    [unroll]for(z=0;z<ROWS;++z){
        v=x[z];
        butterfly(v,b,256u,side);
        [unroll]for(r=0;r<4;++r)ga[1024u*z+b+256u*r]=v[r];
    }
    GroupMemoryBarrierWithGroupSync();[unroll]for(z=0;z<ROWS;++z)turn(1024u*z,b,64u,side);
    GroupMemoryBarrierWithGroupSync();[unroll]for(z=0;z<ROWS;++z)turn(1024u*z,b,16u,side);
    GroupMemoryBarrierWithGroupSync();[unroll]for(z=0;z<ROWS;++z)turn(1024u*z,b,4u,side);
    GroupMemoryBarrierWithGroupSync();[unroll]for(z=0;z<ROWS;++z)turn(1024u*z,b,1u,side);
    GroupMemoryBarrierWithGroupSync();
    z=(b>>1u)&1u;
    [unroll]for(r=0;r<8;++r){
        uint i=2u*(b>>2u)+(b&1u)+128u*r;
        uint o=((i&3u)<<8u)|((i&12u)<<4u)|(i&48u)|((i>>4u)&12u)|(i>>8u);
        state.Store2(workAt(down?uint2(row+z,i):uint2(i,row+z)),asuint(ga[1024u*z+o]));
    }
}
float2 normal2(uint seed){
    float2 u=float2(scramble(seed)&0xffffffu,scramble(seed^0x9e3779b9u)&0xffffffu)*(1./16777216.);
    float2 d;sincos(tau*u.y,d.y,d.x);
    return d*sqrt(-2*log(max(1.e-7,u.x)));
}
// Height and rise share one transform as its two real parts. Every pair of
// opposite waves turns by w dt: exact for any step.
[numthreads(8,8,1)] void Travel(uint3 id:SV_DispatchThreadID){
    uint2 s=id.xy,o=(swellSide-s)&(swellSide-1u);
    uint c=s.x+swellSide*s.y,m=o.x+swellSide*o.y;
    if(c>m)return;
    float2 z=asfloat(state.Load2(workAt(s))),y=asfloat(state.Load2(workAt(o)));
    int2 f=int2(s)-(int2(s)>=N/2?N:0);
    float2 way=float2(f)*(tau/(N*dx));
    float k=length(way);
    float2 h=0,v=0;
    [branch]if(k>0){
        const float all=1./float(N*N);
        h=.5*all*float2(z.x+y.x,z.y-y.y);
        v=.5*all*float2(z.y+y.y,y.x-z.x);
        // Gravity, and the skin of the water for the shortest (7.3e-5 m^3/s^2).
        float w=sqrt((gravity*k+7.3e-5*k*k*k)*tanh(min(20.,k*depth))),si,co;
        sincos(w*dt,si,co);
        float2 a=h*co+v*(si/w),b=v*co-h*(w*si);
        // Friction takes the short waves first. Clean water has 2 nu k^2 with
        // nu=1e-6 m^2/s; a skin of dust or salt makes that a few times more.
        // 2.2e-4, as it was here, is olive oil.
        float loss=fade+2.4e-5*k*k,keep=exp(-loss*dt);
        h=a*keep;v=b*keep;
        // The wind pushes too: small pressure patches at random, balanced by
        // that friction. Their sizes are those of a real wind sea (JONSWAP,
        // Hasselmann et al. 1973): highest at one length that the wind speed
        // and the stretch of open water give, falling off as k^-4 below it.
        // The crests lie across the wind; the shorter, the less strictly.
        [branch]if(breeze>0&&k>.55*peak){
            float cosine=dot(way,float2(.83,.56))/k,dk=tau/(N*dx),r=k/peak,s2=sqrt(r)-1;
            float level=breeze*dk/(k*k)*exp(-.625/(r*r)+.597*exp(-78.*s2*s2)),fill=(flags&1u)?1:sqrt(saturate(2*loss*dt));
            float around=.38*smoothstep(1.5,9.,r),with=max(around,.8*max(0,cosine)),against=max(.45*around,.8*max(0,-cosine));
            float2 on=normal2(c*2u+serial*0x01000193u)*(level*fill*with),
                   off=normal2(c*2u+1u+serial*0x01000193u)*(level*fill*(cosine>0?.45*around:against));
            if(cosine<0)on*=.45*around/max(1.e-4,with);
            off.y=-off.y;
            h+=on+off;
            float2 d=(on-off)*w;
            v+=float2(d.y,-d.x);
        }
    }
    state.Store2(workAt(s),asuint(float2(h.x-v.y,h.y+v.x)));
    if(m!=c)state.Store2(workAt(o),asuint(float2(h.x+v.y,v.x-h.y)));
}
float2 waveAt(int2 s){return asfloat(state.Load2(workAt(uint2(s&(N-1)))));}
[numthreads(8,8,1)] void Rise(uint3 id:SV_DispatchThreadID){
    int2 s=int2(id.xy);
    uint n=cells(),c=slotOf(s);
    float2 z=waveAt(s),e=waveAt(s+int2(1,0)),w=waveAt(s-int2(1,0)),o=waveAt(s+int2(0,1)),u=waveAt(s-int2(0,1));
    float hull=f16tof32(state.Load(swellHull(n,c))&65535u);
    float2 slope=float2(e.x-w.x,o.x-u.x)*(.5/dx);
    // Breaking: a crest falls apart where the water would have to fall faster
    // than about a third of g, which for a wave is the same as a slope of
    // 1 : 3 (a k < .44, Stokes). It loses height there and takes in air.
    float steep=length(slope),breaks=smoothstep(.34,.70,steep)*(hull>0?0:1);
    z=lerp(z,.25*(e+w+o+u),min(.8,14*dt*breaks));
    state.Store2(swellWave(n,c),asuint(z-float2(hull,0)));
    float foam=asfloat(state.Load(swellFoam(n,ping,c)));
    // On its steep side a wave rises and falls as fast as its water goes round,
    // so short ripples lose height there but take in no air (micro-breakers).
    float gain=3.*dt*breaks*airTaken(abs(z.y))*(1-foam);
    foam=saturate(foam+gain);
    if(gain>0)foamUp(gain,worldCell(s),0,c*2u+1u+serial*0x01000193u);
    state.Store(swellFoam(n,ping,c),asuint(foam));
    // Linear waves know no upper limit; the picture has one.
    float h=z.x,r=rcp(1+h*h/(most*most)),q=sqrt(r);
    slope*=r*q;h*=q;
    state.Store2(swellShown(n,0u,uint2(s)),uint2(f32tof16(h)|(f32tof16(foam)<<16u),f32tof16(slope.x)|(f32tof16(slope.y)<<16u)));
}
// The lumps drift with the current and what is left of the stir they came
// from. In dense froth they hold each other up; alone they burst early.
[numthreads(64,1,1)] void Froth(uint3 id:SV_DispatchThreadID){
    uint n=cells(),a=frothLump(n,id.x);
    float4 at=asfloat(state.Load4(a));
    uint4 more=state.Load4(a+16u);
    float life=asfloat(more.x);
    if(flags&1u){state.Store(a+16u,0u);return;}
    if(life<=0||at.w>=life)return;
    int2 w=int2(floor(at.xy/dx));
    if(any(w<int2(ox,oz)+2)||any(w>=int2(ox,oz)+N-2)){state.Store(a+16u,0u);return;}
    uint c=slotOf(w);
    float2 v=asfloat(more.zw),g=(at.xy-float2(originX,originZ))/pitch,t=frac(g),drift=0;
    float wet=0;
    [unroll]for(uint q=0;q<4;++q){
        uint i=at4(g,q);
        float part=((q&1u)?t.x:1-t.x)*((q>>1u)?t.y:1-t.y)*saturate(F(hF,i)*4);
        wet+=part;drift+=part*float2(F(uF,i),F(wF,i));
    }
    at.xy+=(drift/max(.05,wet)+v)*dt;
    v*=exp(-1.4*dt);
    uint white=state.Load(swellFroth(n,c));
    if((white>>16u)>20u)at.z=lerp(at.z,(white&65535u)*(1./8192.)-4,1-exp(-12*dt));
    else at.z*=exp(-3*dt);
    float dense=asfloat(state.Load(swellFoam(n,ping,c)));
    at.w+=dt*(1+1.6*saturate(1-3*dense))+(wet<.3?1:0);
    state.Store4(a,asuint(at));
    state.Store2(a+24u,asuint(v));
}
// The same surface for the eye farther away: `axis` is the level to fill.
[numthreads(8,8,1)] void Shrink(uint3 id:SV_DispatchThreadID){
    uint n=cells();
    float4 sum=0;
    if(axis==1u)[unroll]for(uint j=0;j<4;++j)   // everybody has read it
        state.Store(swellFroth(n,slotOf(int2(2u*id.xy+uint2(j&1u,j>>1u)))),0);
    [unroll]for(uint k=0;k<4;++k){
        uint2 v=state.Load2(swellShown(n,axis-1u,2u*id.xy+uint2(k&1u,k>>1u)));
        sum+=.25*f16tof32(uint4(v.x&65535u,v.x>>16u,v.y&65535u,v.y>>16u));
    }
    state.Store2(swellShown(n,axis,id.xy),uint2(f32tof16(sum.x)|(f32tof16(sum.y)<<16u),f32tof16(sum.z)|(f32tof16(sum.w)<<16u)));
}
[numthreads(8,1,1)] void Publish(uint3 id:SV_DispatchThreadID){
    [branch]if(id.x<solidCount()){
        Solid b=solidAt(id.x);
        state.Store(calmAt(id.x),asuint(levelAround(b.c,max(b.half.x,max(b.half.y,b.half.z)))));
    }
    if(id.x)return;
    state.Store4(swellBase(cells()),uint4(flags>>1u,asuint(ox),asuint(oz),asuint(dx)));
    if(drop.z>0)nearSplash(drop.xy,drop.z,drop.w);
}

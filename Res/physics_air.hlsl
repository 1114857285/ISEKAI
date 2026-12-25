// AI_NAV_PHYSICS_AIR. The air around whatever burns, boils, freezes or blows:
// one window of cells with speed, warmth and four things that it carries. See
// Physics/PhysicsGpuAir.h. Stable fluids (Stam 1999; GPU Gems 3, chapter 30)
// with a divergence that heat makes (Feldman, O'Brien and Arikan 2003): hot
// gas takes more room, which is all that an explosion is here.
//
//   speed.xyz  m/s           speed.w  soot, share of what makes it opaque
//   mix.x      kelvin over the weather
//   mix.y      2 H2 + O2, share of the volume
//   mix.z      vapour of wood and leaves, share
//   mix.w      steam, share
//
// No effect has a rule of its own. A flame is vapour that is hot and has air; a
// bang is a mixture that needs none; mist is steam below its dew point.
cbuffer Air : register(b0) {
    float3 origin; float dx;
    int3 shift; float dt;
    uint3 n; uint sources;
    uint streams; float clock; uint flags; uint sweep;   // flags 1: begin empty
    float4 sunward;                                      // xyz
};
struct Source { uint cell; float gas,vapour,steam,soot,heat; };          // m^3, MJ
struct Stream { float3 from; float radius; float3 way; float reach; float push,kelvin,vapour,lift; float bottom,top,pad0,pad1; };
Texture3D<float4> speed : register(t0);
Texture3D<float4> mix : register(t1);
Texture3D<float4> spin : register(t2);
Texture3D<float> solid : register(t3);
Texture3D<float> press : register(t4);
Texture3D<float> swell : register(t5);
StructuredBuffer<Source> given : register(t8);
StructuredBuffer<Stream> blown : register(t9);
StructuredBuffer<float2> chill : register(t10);          // by column: K under the weather, the lowest free cell
RWTexture3D<float4> outA : register(u0);
RWTexture3D<float4> outB : register(u1);
RWTexture3D<float> outC : register(u2);
RWByteAddressBuffer report : register(u3);
SamplerState smooth : register(s0);
SamplerState tiled : register(s1);

static const float ambient=288;
static const float gasLights=545,vapourLights=300;       // K over the weather
bool inside(int3 p){return all(p>=0)&&all(p<int3(n));}
bool stone(int3 p){return inside(p)&&solid.Load(int4(p,0))>.5;}

// ---------------------------------------------------------------------------
[numthreads(1,1,1)]
void Open(uint3 id:SV_DispatchThreadID){report.Store4(0,uint4(0,0,0,0));}

[numthreads(8,8,4)]
void Advect(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id),was=p+shift;
    if((flags&1u)||stone(p)){outA[id]=0;outB[id]=0;outC[id]=0;return;}
    float3 q=float3(was)+.5,size=float3(n);
    float3 v=inside(was)?speed.Load(int4(was,0)).xyz:0;
    v=speed.SampleLevel(smooth,(q-.5*dt/dx*v)/size,0).xyz;
    float3 back=q-dt/dx*v;
    float4 a=speed.SampleLevel(smooth,back/size,0);
    float4 m=mix.SampleLevel(smooth,back/size,0);
    // Beyond the window is the weather.
    float3 over=max(0,max(-back,back-size));
    float out_=saturate(1-max(over.x,max(over.y,over.z)));
    m*=out_;a.w*=out_;
    float3 margin=min(float3(p)+.5,size-float3(p)-.5);
    a.xyz*=saturate(1-dt*1.5*saturate(1-min(margin.x,min(margin.y,margin.z))/4));

    // Whirls that the grid is too coarse to keep (Fedkiw, Stam and Jensen 2001).
    if(all(was>0)&&all(was<int3(n)-1)){
        float3 w=spin.Load(int4(was,0)).xyz;
        float3 g=float3(spin.Load(int4(was+int3(1,0,0),0)).w-spin.Load(int4(was-int3(1,0,0),0)).w,
                        spin.Load(int4(was+int3(0,1,0),0)).w-spin.Load(int4(was-int3(0,1,0),0)).w,
                        spin.Load(int4(was+int3(0,0,1),0)).w-spin.Load(int4(was-int3(0,0,1),0)).w);
        a.xyz+=dt*3.2*dx*cross(g*rcp(length(g)+.05),w)*saturate(m.x/90+a.w*2+4*(m.w+m.y));
    }
    float kelvin=m.x,gas=m.y,vapour=m.z,steam=m.w,soot=a.w;
    // Streams from a hand, and columns of cold air.
    float3 at=origin+dx*(float3(p)+.5);
    float before=kelvin;
    [loop]for(uint k=0;k<streams;++k){
        Stream s=blown[k];
        float w;float3 to;
        if(s.reach>0){
            float3 d=at-s.from;
            float along=dot(d,s.way);
            if(along<0||along>s.reach)continue;
            float r=.35*s.radius+along/7;
            float3 off=d-along*s.way;
            w=exp(-dot(off,off)/(r*r))*(1-.75*along/s.reach);
            to=s.way*s.push+float3(0,s.lift,0);
            // What burns leaves the hand hot, and goes on burning on its way: a
            // jet of drops that gives its vapour off as it flies.
            float wide=.38*s.radius+.075*along;
            float mouth=exp(-dot(off,off)/(wide*wide))*saturate(1.15-along/(.85*s.reach));
            if(mouth>.02&&s.vapour>0){
                vapour=max(vapour,mouth*s.vapour);
                kelvin=max(kelvin,mouth*s.kelvin);
            }
            a.xyz+=(to-a.xyz)*(1-exp(-dt*9*w))*step(.02,w);
        }else{
            float2 d=at.xz-s.from.xz;
            w=(1-smoothstep(.65,1.15,length(d)/s.radius))*step(s.bottom,at.y)*(1-smoothstep(s.top-6,s.top,at.y));
            if(w<=0)continue;
            kelvin+=(s.kelvin-kelvin)*(1-exp(-dt*2.2*w));
            a.y+=(s.lift-a.y)*(1-exp(-dt*1.5*w));
        }
    }
    // AI_NAV_PHYSICS_AIR_COLD. Air that lies on something cold.
    float2 under=chill[p.x+n.x*p.z];
    int over_=p.y-int(under.y);
    if(under.x<-1&&over_>=0&&over_<2)kelvin+=min(0,under.x-kelvin)*(1-exp(-dt*(over_?.7:2.6)));
    // Is it lit? A flame crosses one cell in a step.
    float near=kelvin;
    float3 e=1/size;
    near=max(near,mix.SampleLevel(smooth,back/size+float3(e.x,0,0),0).x);
    near=max(near,mix.SampleLevel(smooth,back/size-float3(e.x,0,0),0).x);
    near=max(near,mix.SampleLevel(smooth,back/size+float3(0,e.y,0),0).x);
    near=max(near,mix.SampleLevel(smooth,back/size-float3(0,e.y,0),0).x);
    near=max(near,mix.SampleLevel(smooth,back/size+float3(0,0,e.z),0).x);
    near=max(near,mix.SampleLevel(smooth,back/size-float3(0,0,e.z),0).x);
    float hot=kelvin;
    if(gas>.0005&&near>gasLights){
        // Oxyhydrogen brings its own oxygen: all of it, at once. Below 4% it
        // goes out.
        float used=gas*(gas>.04?1-exp(-dt*70):1-exp(-dt*2));
        gas-=used;
        float mol=used*ambient/(ambient+max(0,kelvin));        // what was there in cold cubic metres
        hot=min(max(hot,2900),hot+used*7200/1.21);
        steam+=.66*used;
        float mj=mol*dx*dx*dx*7.2;
        uint kj=uint(mj*1000+.5);
        if(kj>0){
            uint o;
            report.InterlockedAdd(0,kj,o);report.InterlockedAdd(4,(kj*id.x)>>4,o);
            report.InterlockedAdd(8,(kj*id.y)>>4,o);report.InterlockedAdd(12,(kj*id.z)>>4,o);
        }
    }
    if(vapour>.0005&&near>vapourLights){
        // Vapour needs nine times its volume of air, and mixes with it as fast
        // as the eddies of a cell turn.
        float air=max(0,1-vapour-gas-steam)*saturate((1750-hot)/600);
        float used=min(vapour,air/9)*(1-exp(-dt*7));
        vapour-=used;
        hot+=used*16000/1.21;
        soot+=used*2.3;
        steam+=used*.12;
    }
    // Soot glows its heat away, all of it is stirred into the air around.
    float glow=(hot+ambient)/1700;
    hot-=dt*(hot>0?620*glow*glow*glow*glow*(.35+saturate(4*soot))*step(120,hot):0)+hot*(1-exp(-dt*.22));
    soot*=exp(-dt*(hot>900?.55:.11));
    vapour*=exp(-dt*.12);gas*=exp(-dt*.04);
    steam*=exp(-dt*.16);
    // Lighter than what is around: warm, or made of light molecules.
    float lift=(max(-60,hot)/ambient+.59*gas+.38*steam-.1*vapour-.05*soot);
    a.y+=dt*9.81*clamp(lift,-.3,2.4);
    float more=(hot-before)/(ambient+max(before,-60));
    outA[id]=float4(clamp(a.xyz,-140,140),max(0,soot));
    outB[id]=float4(clamp(hot,-90,3300),saturate(gas),saturate(vapour),saturate(steam));
    outC[id]=clamp(more/max(dt,1.e-3),-6,150);
}

// What the ground, the water and burning things gave since the last step: each
// cell comes once (GpuAir::Add puts them together).
[numthreads(64,1,1)]
void Feed(uint3 id:SV_DispatchThreadID){
    if(id.x>=sources)return;
    Source s=given[id.x];
    uint3 p=uint3(s.cell&1023u,(s.cell>>10)&1023u,s.cell>>20);
    if(any(p>=n))return;
    float4 a=outA[p],m=outB[p];
    float room=dx*dx*dx;
    float adds=(s.gas+s.vapour+s.steam)/room;
    float rise=s.heat/(1.21e-3*room*ambient/(ambient+max(0,m.x)));
    float to=min(max(m.x,3000),m.x+rise);
    if(s.heat<0)to=max(min(m.x,-18.),m.x+rise);                       // no colder than the ice that did it
    if(s.steam>0)to=max(to,min(80,to+80*s.steam/room));
    float grown=(to-m.x)/(ambient+max(0,m.x));
    m.x=to;
    m.yzw=saturate((m.yzw+float3(s.gas,s.vapour,s.steam)/room)/max(1,1+.5*adds));
    a.w+=s.soot/room;
    if(adds>0)a.y=max(a.y,min(6,3*adds));
    outA[p]=a;outB[p]=m;outC[p]=outC[p]+clamp((grown+min(adds,1))/max(dt,1.e-3),-4,150);
}

// ---------------------------------------------------------------------------
float3 flow(int3 p){return speed.Load(int4(clamp(p,0,int3(n)-1),0)).xyz;}
[numthreads(8,8,4)]
void Diverge(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id);
    if(stone(p)){outC[id]=0;return;}
    float3 v=flow(p);
    float3 hi=float3(flow(p+int3(1,0,0)).x,flow(p+int3(0,1,0)).y,flow(p+int3(0,0,1)).z);
    float3 lo=float3(flow(p-int3(1,0,0)).x,flow(p-int3(0,1,0)).y,flow(p-int3(0,0,1)).z);
    hi=.5*(hi+v);lo=.5*(lo+v);
    if(stone(p+int3(1,0,0)))hi.x=0;if(stone(p+int3(0,1,0)))hi.y=0;if(stone(p+int3(0,0,1)))hi.z=0;
    if(stone(p-int3(1,0,0)))lo.x=0;if(stone(p-int3(0,1,0)))lo.y=0;if(stone(p-int3(0,0,1)))lo.z=0;
    float3 d=hi-lo;
    outC[id]=(d.x+d.y+d.z)*dx-swell.Load(int4(p,0))*dx*dx;
}
float beside(int3 p,float own){return inside(p)?(solid.Load(int4(p,0))>.5?own:press.Load(int4(p,0))):0;}
[numthreads(8,8,4)]
void Relax(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id),q=p+(sweep?0:shift);
    if((flags&1u)&&!sweep){outC[id]=0;return;}
    if(stone(p)){outC[id]=0;return;}
    float own=inside(q)?press.Load(int4(q,0)):0;
    float sum=beside(q+int3(1,0,0),own)+beside(q-int3(1,0,0),own)+beside(q+int3(0,1,0),own)
             +beside(q-int3(0,1,0),own)+beside(q+int3(0,0,1),own)+beside(q-int3(0,0,1),own);
    outC[id]=(sum-swell.Load(int4(p,0)))/6;               // here swell holds what Diverge left
}
[numthreads(8,8,4)]
void Project(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id);
    if(stone(p)){outA[id]=0;return;}
    float own=press.Load(int4(p,0));
    float4 a=speed.Load(int4(p,0));
    float3 g=float3(beside(p+int3(1,0,0),own)-beside(p-int3(1,0,0),own),
                    beside(p+int3(0,1,0),own)-beside(p-int3(0,1,0),own),
                    beside(p+int3(0,0,1),own)-beside(p-int3(0,0,1),own));
    a.xyz-=.5*g/dx;
    if(stone(p+int3(1,0,0)))a.x=min(a.x,0);if(stone(p-int3(1,0,0)))a.x=max(a.x,0);
    if(stone(p+int3(0,1,0)))a.y=min(a.y,0);if(stone(p-int3(0,1,0)))a.y=max(a.y,0);
    if(stone(p+int3(0,0,1)))a.z=min(a.z,0);if(stone(p-int3(0,0,1)))a.z=max(a.z,0);
    outA[id]=float4(clamp(a.xyz,-140,140),a.w);
}
[numthreads(8,8,4)]
void Curl(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id);
    float3 x=flow(p+int3(1,0,0))-flow(p-int3(1,0,0)),y=flow(p+int3(0,1,0))-flow(p-int3(0,1,0)),z=flow(p+int3(0,0,1))-flow(p-int3(0,0,1));
    float3 w=.5*float3(y.z-z.y,z.x-x.z,x.y-y.x)/dx;
    outA[id]=float4(w,length(w));
}

// ---------------------------------------------------------------------------
// What can be seen. Steam shows as droplets once there is more of it than air
// of that warmth holds; thin steam is clear air again.
float dew(float kelvin){return .017*exp(clamp(kelvin,-60,85)/15.5);}
// The weather brings 8 g of water in a cubic metre: below 8 degrees it starts to show.
// Far below freezing it thins out again: the droplets turn into few large crystals, and
// into rime on whatever stands there (Bergeron), so that a deep frost can be seen through.
float chilled(float kelvin){float w=max(0,.011-dew(kelvin));return w*7/(1+700*w)*lerp(1,.10,smoothstep(-17,-32,kelvin));}
float fog(float4 m){return max(0,m.w-.6*dew(m.x))+chilled(m.x);}
// Per 4 x 4 x 4 cells: the mean speed and the greatest warmth for the CPU, and
// the most that a ray can meet for the picture.
[numthreads(4,4,4)]
void Pool(uint3 id:SV_DispatchThreadID){
    uint3 c=n/4;
    if(any(id>=c))return;
    float3 v=0;float kelvin=-100,most=0,least=1000,amount=0;
    [loop]for(uint k=0;k<64;++k){
        int3 p=int3(4*id+uint3(k&3u,(k>>2)&3u,k>>4));
        float4 a=speed.Load(int4(p,0)),m=mix.Load(int4(p,0));
        v+=a.xyz/64;kelvin=max(kelvin,m.x);least=min(least,m.x);
        most=max(most,max(a.w+3*fog(m),saturate((m.x-420)/200)));
        amount=max(amount,m.y+m.z+m.w+a.w);
    }
    if(kelvin<10)kelvin=min(kelvin,least);
    outC[id]=most;
    uint i=id.x+c.x*(id.y+c.y*id.z);
    report.Store2(16+8*i,uint2(f32tof16(v.x)|f32tof16(v.y)<<16,f32tof16(v.z)|(uint(clamp(kelvin*.5+64,0,2047))|uint(clamp(amount*31+.99,0,31))<<11)<<16));
}
// Light that gets here from the sun, on every other cell.
[numthreads(4,4,4)]
void Shade(uint3 id:SV_DispatchThreadID){
    float3 q=(float3(id)*2+1),step_=normalize(sunward.xyz)*1.7;
    float thick=0;
    [loop]for(uint k=1;k<14;++k){
        float3 s=(q+step_*(k-.5))/float3(n);
        if(any(s<0)||any(s>1))break;
        thick+=speed.SampleLevel(smooth,s,0).w*2.6+fog(mix.SampleLevel(smooth,s,0))*5;
    }
    outC[id]=exp(-thick*1.7*dx*.55);
}
// Four octaves in one texture that repeats, 64 cells wide.
float hash(int3 p,int period){
    p=((p%period)+period)%period;
    uint h=uint(p.x)*374761393u+uint(p.y)*668265263u+uint(p.z)*2147483647u+uint(period)*1274126177u;
    h=(h^(h>>13))*1274126177u;h^=h>>16;
    return (h&0xffffffu)/16777215.;
}
float lump(float3 p,int period){
    int3 c=int3(floor(p));float3 f=p-c;f=f*f*(3-2*f);
    float a[8];
    [unroll]for(uint k=0;k<8;++k)a[k]=hash(c+int3(k&1u,(k>>1)&1u,k>>2),period);
    return lerp(lerp(lerp(a[0],a[1],f.x),lerp(a[2],a[3],f.x),f.y),lerp(lerp(a[4],a[5],f.x),lerp(a[6],a[7],f.x),f.y),f.z);
}
[numthreads(4,4,4)]
void Grain(uint3 id:SV_DispatchThreadID){
    float3 p=(float3(id)+.5)/64;
    float a=lump(p*4,4),b=lump(p*8,8),c=lump(p*16,16),d=lump(p*32,32);
    float ridge=1-abs(2*(.62*b+.38*c)-1);
    outA[id]=float4(.5*a+.27*b+.15*c+.08*d,ridge,.55*b+.3*c+.15*d,.6*c+.4*d);
}

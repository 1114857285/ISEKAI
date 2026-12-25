// Fine material released by Crown's excavation and fracture simulation.
// World metres. A record describes one real arrival, never a timed emitter.
#include "fracture_units.hlsli"
cbuffer MoteView:register(b0){
    row_major float4x4 vp;
    float3 eye;float clock;
    float3 right;float lifetime;
    float3 up;float pixels;
    float3 sun;float clipA;
    float2 origin;float pitch;float clipB;
    uint nx,nz,first,count;
    uint retained,wrap;float groundY;uint padding;
};
struct Fine { float3 p; float size; float3 v; uint seed; };
struct Stamped { Fine grain; float born; };
StructuredBuffer<Fine> incoming:register(t0);
StructuredBuffer<float> terrain:register(t1);
ByteAddressBuffer visible:register(t2);
Texture2D<float> sceneDepth:register(t3);
RWStructuredBuffer<Stamped> history:register(u0);
RWByteAddressBuffer outputList:register(u1);
static const uint header=16,recordBytes=48;

float random01(uint seed){
    seed^=seed>>16;seed*=0x7feb352du;
    seed^=seed>>15;seed*=0x846ca68bu;
    seed^=seed>>16;
    return (seed&0xffffffu)*(1.0/16777216.0);
}
float heightAt(float2 xz){
    // Same A-D diagonal and live heights used by the terrain draw.
    float2 uv=clamp((xz-origin)/pitch,float2(0,0),float2(nx-1,nz-1));
    uint2 base=min(uint2(uv),uint2(nx-2,nz-2));
    float2 f=uv-base;
    uint i=base.x+base.y*nx;
    float a=terrain[i],b=terrain[i+1],c=terrain[i+nx],d=terrain[i+nx+1];
    return groundY+a*(1-max(f.x,f.y))+d*min(f.x,f.y)+b*max(f.x-f.y,0)+c*max(f.y-f.x,0);
}

[numthreads(64,1,1)]
void DriftCS(uint id:SV_DispatchThreadID){
    if(id>=count)return;
    uint ticket=(first+id)&wrap;
    Stamped parcel;
    // New and retained tickets never overlap, including across a wrap.
    // Stamp first, even off-screen. Turning back must reveal the same arc.
    [branch] if(id>=retained){
        parcel.grain=incoming[id-retained];
        parcel.born=clock;
        history[ticket]=parcel;
    }else parcel=history[ticket];
    Fine fine=parcel.grain;
    float age=clock-parcel.born;
    if(!(age>=0 && age<lifetime && fine.size!=0) ||
        !all(isfinite(fine.p)) || !all(isfinite(fine.v)) || !isfinite(fine.size))return;

    uint kind=fine.seed>>30;
    bool earth=kind==2,wood=kind==3;
    float a=random01(fine.seed),b=random01(fine.seed+0x2c9277b5u);
    float c=random01(fine.seed^0x3c6ef372u);
    float phase=age/lifetime;
    bool plume=fine.size<0;
    float size=plume?-fine.size:min(fine.size,earth?.45:.24);
    // Linear drag with a constant wind and gravity has an analytic solution.
    // A pair of crosswind components varies smoothly over the incoming cut.
    // Both drift and flutter start with zero derivative, preserving v(0).
    float drag=(plume?1.74:earth?2.54:wood?2.03:1.57)*(.91+.47*b);
    float response=(1-exp(-drag*age))/drag;
    float follow=age-response;
    float gust=parcel.born*.83;
    float3 wind=float3(1.72+.87*sin(fine.p.z*.073-gust),
                       .34+.46*cos(fine.p.x*.081+fine.p.z*.05),
                       .69+.9*cos(fine.p.x*.066+gust));
    float3 terminal=wind-float3(0,plume?.42-.68*c:standardGravity/drag,0);
    float swirl=6.2831853*a+age*(2.2+1.6*b);
    float3 flutter=float3(cos(swirl),.57*sin(swirl*1.53),sin(swirl));
    float3 at=fine.p+fine.v*response+terminal*follow+flutter*(follow*(.20+.53*c));
    float4 clip=mul(float4(at,1),vp);
    if(!(clip.w>.37 && clip.z>0 && clip.z<clip.w) || !all(isfinite(clip)))return;
    float radius=size*(earth?.91:wood?.79:.68)*(.75+.48*a)*(1-.69*phase);
    if(plume)radius=size*(.22+1.10*(1-exp(-1.46*age)))*(.87+.26*a);
    float pixelRadius=radius*pixels/clip.w;
    if(pixelRadius<.086 || any(abs(clip.xy)>clip.w+radius*3))return;
    float height=heightAt(at.xz);
    float clearance=at.y-height;
    if(clearance<-.78*radius)return;

    // Filter subpixel grains by projected area. Within the near metre
    // their contribution dies away instead of filling the entire view.
    float opacity=(earth?.37:wood?.71:.58)*(.68+.32*c);
    if(plume)opacity=(earth?.51:.43)*(.72+.28*c)*(.36+.64*smoothstep(0,.096,age));
    opacity*=smoothstep(.086,.68,pixelRadius)*smoothstep(.77+radius,2.7+3*radius,clip.w);
    opacity*=smoothstep(-.78*radius,.87*radius+.012,clearance);
    opacity*=1-smoothstep((earth?.27:.14)+.18*b,1,phase);
    if(opacity<.0025)return;
    radius=max(radius,.69*clip.w/pixels);

    // Sample the sunward ridge on the same mutable height field. Keep
    // indirect blue skylight in shade and the direct highlight below bloom.
    float crest=heightAt(at.xz+sun.xz*18);
    float lit=smoothstep(-1.75,2.3,at.y+sun.y*18-crest);
    float facing=saturate(dot(normalize(at-eye),sun));
    float3 base=earth?float3(.438,.274,.132):wood?float3(.327,.174,.073):
        kind==1?float3(.293,.265,.227):float3(.398,.337,.236);
    if(plume)base=lerp(base,earth?float3(.36,.19,.074):float3(.63,.531,.397),.51);
    // Burnt wood falls to soot, with some grey ash in it.
    if(wood&&padding&&(fine.seed>>29&1u)){
        base=lerp(float3(.030,.027,.025),float3(.085,.080,.075),b*b);
        if(plume)opacity*=.4;
    }
    float3 light=lerp(float3(.55,.665,.79),float3(1.09,1.01,.882),lit);
    float3 colour=base*light*(.81+.35*b)+float3(.084,.064,.044)*lit*facing*facing;
    float angle=6.2831853*c+age*(a-.5)*(wood?12:4.5);
    float aspect=wood?.24+.26*a:earth?.63+.30*b:.48+.40*a;
    if(plume){
        angle=6.2831853*c+age*(a-.5)*.79;
        aspect=.72+.27*b;
        kind+=4;
    }
    uint slot;
    outputList.InterlockedAdd(4,1,slot);
    uint dest=header+slot*recordBytes;
    outputList.Store4(dest,asuint(float4(at,radius)));
    outputList.Store4(dest+16,asuint(float4(cos(angle),sin(angle),aspect,kind+.99*b)));
    outputList.Store4(dest+32,asuint(float4(colour,opacity)));
}

struct GrainVertex {
    float4 pos:SV_Position;
    float2 st:TEXCOORD0;
    nointerpolation float2 material:TEXCOORD1;
    nointerpolation float4 colour:COLOR0;
};
GrainVertex MoteVS(uint vertex:SV_VertexID,uint instance:SV_InstanceID){
    uint offset=header+instance*recordBytes;
    float4 center=asfloat(visible.Load4(offset));
    float4 axis=asfloat(visible.Load4(offset+16));
    float2 st=float2((vertex==1||vertex==4||vertex==5)?1:-1,
                     (vertex==2||vertex==3||vertex==5)?1:-1);
    float3 major=right*axis.x+up*axis.y;
    float3 minor=up*axis.x-right*axis.y;
    float3 at=center.xyz+(major*st.x+minor*(st.y*axis.z))*center.w;
    GrainVertex q;
    q.pos=mul(float4(at,1),vp);
    q.st=st;
    q.material=float2(axis.w,center.w);
    q.colour=asfloat(visible.Load4(offset+32));
    return q;
}
float cloudNoise(float2 p){
    float2 f=frac(p);
    f=f*f*(3-2*f);
    uint2 i=uint2(int2(floor(p)));
    uint k=i.x*0x2c9277b5u+i.y;
    return lerp(lerp(random01(k),random01(k+0x2c9277b5u),f.x),
                lerp(random01(k+1u),random01(k+0x2c9277b6u),f.x),f.y);
}
[earlydepthstencil]
float4 MotePS(GrainVertex q):SV_Target{
    float d=sceneDepth.Load(int3(int2(q.pos.xy),0));
#if defined(CROWN_WATER_MASK)
    float gap=clipB/(d-clipA)-q.pos.w;  // it is the distance already
#else
    float gap=clipB/(d-clipA)-rcp(q.pos.w);
#endif
    float contact=saturate(gap/(.019+q.material.y*.8));
    float2 uv=q.st;
    float rough=frac(q.material.x)-.5;
    float radial=dot(uv,uv)+uv.x*uv.y*rough*.59;
    float hull=max(abs(uv.x)+.27*abs(uv.y),abs(uv.y)+abs(uv.x+rough)*.33);
    float grain=1-smoothstep(.47,.94,hull);
    float dust=saturate(1-radial);
    float cover=uint(q.material.x)==2?dust*(.61+.39*dust):grain;
    [branch]if(q.material.x>=4){
        float2 seed=rough*float2(114.4,81.3);
        float2 flow=float2(.08,-.15)*clock;
        float broad=cloudNoise(uv*2.47+seed+flow);
        float middle=cloudNoise(uv*5.7+seed.yx+flow.yx*1.37);
        float fine=cloudNoise(uv*13.5+seed+flow*2.59);
        float density=.59*broad+.28*middle+.13*fine;
        float under=saturate(1-radial);
        cover=under*smoothstep(.02,.76,density+.36*under-.21*radial);
        q.colour.rgb*=.73+.48*density;
    }
    float alpha=q.colour.a*cover*contact;
    return float4(q.colour.rgb*alpha,alpha);
}

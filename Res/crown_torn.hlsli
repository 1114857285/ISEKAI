// AI_NAV_WATER_DROPS. Water that has left the body of the water (test build).
// On photographs with a short shutter it is drops, each by itself, with clear
// air between them: threads near where it tore off, single beads further out.
// It has no surface, no lumps and no shadow of its own; where it is dense it is
// white because many drops stand behind each other. It was drawn as a volume
// here, lit as one, and a stone that fell into a lake threw up clouds. Now each
// parcel of water is drawn as some of its drops, and nothing joins them. What
// is too fine to see is a thin mist beside them (crown_mist.hlsli).
//
// One light for all white water: spray, foam and the parcels of the falls.
float3 whiteWater(float3 p,float3 n,float dense){
    float3 right=unit(VP[0].xyz),up=unit(VP[1].xyz),v=unit(eye.xyz-p),light=unit(sun.xyz);
    float shade=lerp(1,Shadow(p+.05*n,right*.001,up*.001,mul(VP,float4(p,1)).w),saturate(sun.w));
    // Drops send most of the light on; a dense cloud of them scatters it back.
    float ahead=saturate(-dot(v,light)),lit=saturate(.45+.55*dot(n,light));
    float3 sunny=sunColor*(.135*lerp(.7,lit,dense)+.13*ahead*ahead*ahead*(1-.6*dense))*shade;
    float3 sky=float3(.25,.315,.37)*lerp(.42,1.1,saturate(.5+.5*n.y));
    return float3(.84,.93,.96)*(sky+sunny);
}
// Water that has not been beaten up is clear: it shows what stands behind it,
// bent, with the sky along its edges and one spark of the sun.
float3 clearWater(float3 p,float2 uv,float3 n,float2 bend,float edge){
    float3 v=unit(eye.xyz-p);
    float3 back=opaqueImage.SampleLevel(waterLinear,saturate(uv+bend),0).rgb;
    float3 sky=skyProbe.SampleLevel(waterLinear,reflect(-v,n),1.5).rgb;
    float spark=pow(saturate(dot(n,unit(unit(sun.xyz)+v))),60.);
    return back*lerp(.92,.62,edge)+sky*(.05+.34*edge)+sunColor*(.45*spark);
}
struct DropVertex {
    float4 pos:SV_POSITION;
    float2 st:TEXCOORD0;
    nointerpolation float4 color:TEXCOORD1; // and how much of the background it hides
    nointerpolation float4 world:TEXCOORD2; // and its radius in pixels
};
// Whether the sun reaches it: one tap, a drop is smaller than a texel.
float dropSun(float3 p){
    [branch]if(shadowParams.x<.5||sun.w<=0)return 1;
    uint count=uint(clamp(cascadeParams.x+.5,1,4));
    [loop]for(uint k=0;k<count;++k){
        float4 c=mul(lightVP[k],float4(p,1));
        if(c.w<=0||any(abs(c.xy)>=c.w)||c.z<=0||c.z>=c.w)continue;
        uint w,h,layers;
        sunMap.GetDimensions(w,h,layers);
        int2 at=int2((c.xy/c.w*float2(.5,-.5)+.5)*float2(w,h));
        return lerp(1,sunMap.Load(int4(clamp(at,0,int2(w,h)-1),k,0)).r>=c.z/c.w-2*shadowParams.y*max(1,cascadeParams.w),saturate(sun.w));
    }
    return 1;
}
// One drop, or the few that fly so close that they look like one. `p` is the
// middle of its parcel, which left the water `age` seconds ago; `room` is how
// far its drops were apart then, `size` how much larger than usual they are.
// It stands for `litres` of the parcel. In truth they are thousands of drops of
// some four millimetres, which hide 1.5 V / d of what is behind them: near by the
// one drop is all that is drawn, and from far, where it would be smaller than a
// pixel, that pixel is as dense as the water that it stands for.
// Each has a direction of its own and keeps it, so they part as they fly.
DropVertex dropOf(uint corner,float3 p,float3 v,float age,float room,float size,float litres,float opacity,float mud,float bright,uint key,float dense=0){
    DropVertex o=(DropVertex)0;
    o.pos=float4(0,0,0,1);
    // Free flight only turns the velocity by gravity: this is how it was thrown.
    float3 thrown=v+float3(0,9.8*age,0);
    float blow=min(dot(thrown,thrown),150.);
    float3 off=float3(randomDrop(key+1u),randomDrop(key+2u),randomDrop(key+3u))*2-1;
    off*=pow(randomDrop(key+4u),1./3.)*rsqrt(max(.01,dot(off,off)));
    float part=.35*(.10+.011*blow);
    p+=off*(room+min(1.6,part*age));
    v+=off*part;
    float4 c=mul(VP,float4(p,1));
    [branch]if(c.w<.3||opacity<=0)return o;
    float metre=c.w*2*screen.y/length(VP[1].xyz);
    // Threads of three centimetres first; the air breaks them up until they are
    // small enough for their speed (Weber number 12), at most six millimetres.
    // Many small ones, few large.
    float lot=randomDrop(key+5u);
    float thick=size*lerp(.010+.030*lot*lot,.005+.013*lot*lot*lot+.022*smoothstep(.94,1.,lot),smoothstep(.05,.9,age));
    // Never smaller than a pixel, or than one of a thousand lines: with a finer
    // screen the same drops would hide a quarter of what they hide.
    float seen=max(thick,.62*max(metre,c.w*.002/length(VP[1].xyz)));
    float3 right=unit(VP[0].xyz),up=unit(VP[1].xyz);
    float2 fly=float2(dot(right,v),dot(up,v));
    float across=length(fly),blur=across*(1./120.);   // the shutter, open for half a frame
    float2 along=across>.05?fly/across:float2(0,1);
    // Near where it tore off it is still a thread, a hand or two long.
    float strand=.16*randomDrop(key+8u)*smoothstep(.8,.1,age)*smoothstep(1.,5.,across);
    float tall=seen+.5*blur+strand;
    // A triangle around the circle.
    float2 st=corner==0u?float2(0,2):corner==1u?float2(-1.7320508,-1):float2(1.7320508,-1);
    float2 q=float2(along.y,-along.x)*(seen*st.x)+along*(tall*st.y);
    o.pos=mul(VP,float4(p+right*q.x+up*q.y,1));
    o.st=st;
    // AI_NAV_WATER_BULK. Each one drawn is hundreds. By itself it shows as one;
    // where they stand behind each other their light and dark even out, and a
    // dense curtain is white with only its threads in it, not a heap of salt.
    // Its light: a lens that shows the bright sky upside down, now and then with
    // the sun in it. No side of a cloud, no shade from its neighbours.
    float3 view=unit(eye.xyz-p);
    float ahead=saturate(-dot(view,unit(sun.xyz))),lit=dropSun(p),glint=randomDrop(key+6u);
    float3 light=float3(.25,.315,.37)*.82+sunColor*lit*(.062+.14*ahead*ahead*ahead+.42*(1-dense)*smoothstep(.94,1.,glint));
    light*=bright*lerp(lerp(.55,1.3,randomDrop(key+7u)),.925,dense)*lerp(1,float3(.92,.70,.44)*float3(1.19,1.07,1.04),mud);
    o.color=float4(float3(.86,.94,.97)*light,opacity*saturate(max(1.7*thick/seen,.12*litres/(seen*seen)))*lerp(1,seen/(tall-.8*strand),.5)*smoothstep(.4,1.6,c.w));
    o.world=float4(p,seen/metre);
    return o;
}
// A parcel of the solver that has come off (`lofted` in physics_flip.hlsl).
bool tornParcel(uint instance,out float3 p,out float3 v,out float age,out float cell,out float opacity,out float thread,out uint key,out uint sub,out float stands,out float dense,out float mud){
    p=v=0;age=cell=opacity=thread=stands=dense=mud=0;key=sub=0u;
    uint n=extent.x*extent.y;
    [branch]if(instance>=loftCapacity)return false;
    uint item=water.Load(loftItem(n,instance)),k=item&0x1fffffu;
    sub=(item>>21u)&3u;stands=exp2(float((item>>23u)&31u)*(1./6.));dense=float((item>>28u)&7u)*(1./7.); // AI_NAV_WATER_ROULETTE
    uint a=flipParticle(n,water.Load(flipBase(n)+FLIP_PING),k);
    uint4 raw=water.Load4(a);
    p=asfloat(raw.xyz);v=asfloat(water.Load3(a+16u));key=raw.w&65535u;
    thread=loftThread(raw.w);
    float open=smoothstep(.08,.62,float((raw.w>>16u)&255u)/255.);
    cell=asfloat(water.Load(flipBase(n)+FLIP_WINDOW+16u));
    float speed=length(v);
    age=float((raw.w>>25u)&63u)/24.;
    // It is told in steps of a 24th of a second, each parcel at a moment of its
    // own (tornFor). In between it goes on evenly, or everything that hangs on it
    // moves by jerks.
    if(age>0&&age<2.6)age+=frac(float(water.Load(flipBase(n)+FLIP_SHOW)>>16u)*(1./65536.)+randomDrop(key+5u))*(1./24.);
    uint i=indexOf(uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent)-1)));
    float over=waterOver(p,i)-swellAt(p.xz,cell).x;
    // A jet of white water is rough with drops all over (Blend).
    float jet=!(item>>31u)?0:saturate(1.6*asfloat(water.Load(a+28u))-.6)*smoothstep(2.,5.,speed)*smoothstep(1.2,2.6,over); // not on a wave: that has a surface
    thread=max(thread,.45*jet);open=max(open,jet);
    [branch]if(open<=.05)return false;
    [branch]if(!(raw.w&flipAloft)){
        // Near the rim only what has really left the water is seen.
        float free=particleShare(p.xz)*particleSeam(p.xz,false);
        if(over<lerp(.6,.2,free)&&free<.93)return false;
    }
    mud=loftMud(raw.w);
    // A litre that lies on the water is water.
    opacity=smoothstep(.05,.4,open)*max(smoothstep(.9,2.4,speed)*smoothstep(0.,.25,over),smoothstep(.12,.45,over));
    return opacity>0;
}
DropVertex DropTornVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DropVertex none=(DropVertex)0;
    none.pos=float4(0,0,0,1);
    float3 p,v;float age,cell,opacity,thread,stands,dense,mud;uint key,sub;
    if(!tornParcel(instance,p,v,age,cell,opacity,thread,key,sub,stands,dense,mud))return none;
    uint k=2u*sub+id/3u;
    // The sheet tore into threads with gaps between them, and what was a gap
    // stays one: few drops, and duller ones, with less water behind them.
    float many=float(dropsTorn)*lerp(.14,1.,thread);
    if(float(k)>=many)return none;
    // As far apart as the parcels themselves soon are, or each parcel of a thin
    // spray shows as a tuft of eight drops.
    return dropOf(id%3u,p,v,age,cell*lerp(.55,1.6,smoothstep(0.,.3,age)),min(1.6,pow(stands,1./3.)),125.*cell*cell*cell*stands/many,opacity*saturate(many-k),mud,lerp(.72,1.12,thread),randomBits(key*97u+k*7919u+13u),dense);
}
// A puff of spray (AI_NAV_WATER_PUFF): up to a tonne of water that flies alike.
bool puffAt(uint instance,out float3 p,out float3 v,out float age,out float reach,out float litres,out float mud,out uint key){
    p=v=0;age=reach=litres=mud=0;key=0u;
    uint offset=dropBase(extent.x*extent.y,waterFields&1u)+headerBytes+instance*dropBytes;
    float4 a=asfloat(water.Load4(offset));
    uint4 b=water.Load4(offset+16);
    // What rides inside a spout is part of the spout.
    if(a.w<0||a.w>.5*puffGone||((b.w>>30u)==1u&&(b.w&0x20000000u)==0))return false;
    p=a.xyz;v=asfloat(b.xyz);age=a.w;key=b.w&4095u;
    reach=puffReach(b.w);litres=float(puffLitres(b.w));
    uint i=indexOf(uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent-1))));
    mud=smoothstep(.000041,.00095,waterField(SILT+(waterFields&1u),i)/max(.03,channelDepth(i)));
    return true;
}
DropVertex DropPuffVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DropVertex none=(DropVertex)0;
    none.pos=float4(0,0,0,1);
    float3 p,v;float age,reach,litres,mud;uint key;
    [branch]if(instance>=flyCapacity)return none;
    uint item=water.Load(flyItem(extent.x*extent.y,instance));                    // AI_NAV_WATER_FLYING
    if(!puffAt(item&0xfffffu,p,v,age,reach,litres,mud,key))return none;
    uint k=blockDrops*((item>>20u)&7u)+id/3u;
    float many=min(float(dropsPuff),4*litres),stands=flyStands(item>>23u);
    if(float(k)>=many)return none;
    float opacity=smoothstep(0,.06,age)*(1-smoothstep(1.8,4.2,age))*saturate(many-k);
    return dropOf(id%3u,p,v,age,.12+1.29*reach,clamp(pow(litres*(4./dropsPuff),1./3.),1.,2.)*min(1.6,pow(stands,1./3.)),litres*stands/many,opacity,mud,1,randomBits(key*97u+k*7919u+13u));
}
// AI_NAV_WATER_CREST. A lump that a wave has thrown up, as wide as a column of
// the depth field. Each is drawn as four drops a litre, as all water in the air. Which ones is settled by where it left (its
// edge, the level of the water then), and that never changes on the way: or
// other ones were drawn in every frame, and the sky was full of things that
// twitched.
bool crestAt(uint instance,uint one,out float3 p,out float3 v,out float age,out float litres,out float mud,out uint key,out uint k,out float stands){
    p=v=0;age=litres=mud=stands=0;key=k=0u;
    uint n=extent.x*extent.y;
    if(instance>=crestCapacity)return false;
    uint item=water.Load(crestLump(n,instance));                                 // AI_NAV_WATER_FLYING
    k=blockDrops*((item>>19u)&7u)+one;stands=flyStands(item>>22u);
    uint offset=fallBase(n,waterFields&1u)+fallHeaderBytes+(item&0x7ffffu)*fallBytes;
    uint4 a=water.Load4(offset),c=water.Load4(offset+32u);
    float4 b=asfloat(water.Load4(offset+16u));
    litres=1000.*float(a.w)*fallUnit;
    if(litres<=0)return false;
    p=asfloat(a.xyz);v=b.xyz;age=max(0,b.w);
    mud=smoothstep(.000041,.00095,asfloat(c.x));
    key=randomBits(c.w*31u^randomBits(c.y)+k*7919u+13u);
    // Where along its column it left, and how much faster or slower.
    p.xz+=.5*pitch*(float2(randomDrop(key+1u),randomDrop(key+3u))*2-1);
    float3 own=(float3(randomDrop(key+4u),randomDrop(key+5u),randomDrop(key+6u))*2-1)*(.10*abs(v.y+9.8*age));
    v+=own;p+=own*age;
    return true;
}
DropVertex DropCrestVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DropVertex none=(DropVertex)0;
    none.pos=float4(0,0,0,1);
    float3 p,v;float age,litres,mud,stands;uint key,k;
    if(!crestAt(instance,id/3u,p,v,age,litres,mud,key,k,stands))return none;
    float many=clamp(4*litres,1.,float(crestDrops));
    if(float(k)>=many)return none;
    return dropOf(id%3u,p,v,age,.12,clamp(pow(litres*(4./crestDrops),1./3.),1.,1.6)*min(1.6,pow(stands,1./3.)),litres*stands/many,saturate(many-k)*smoothstep(0.,.05,age)*(1-smoothstep(2.4,4.2,age)),mud,1,key+17u);
}
[earlydepthstencil]
float4 DropPS(DropVertex q):SV_Target{
    float r2=dot(q.st,q.st),fall=1-r2;
    clip(fall);
    float z=viewZ(q.pos),alpha=q.color.w*saturate(1.8*fall);
    float3 color=q.color.rgb;
    // Near enough to see into it: clear, the world bent in it, bright at its rim.
    [branch]if(q.world.w>3.){
        float nz=sqrt(fall);
        float3 right=unit(VP[0].xyz),up=unit(VP[1].xyz),n=unit(right*q.st.x+up*q.st.y+unit(eye.xyz-q.world.xyz)*nz);
        float3 clear=clearWater(q.world.xyz,q.pos.xy*screen.xy,n,-q.st*float2(1,-1)*(q.world.w*4*screen.xy),1-nz);
        color=lerp(color,clear,.8*smoothstep(3.,8.,q.world.w));
    }
    alpha*=jetVeil(q.pos.xy,z);
    return float4(color*alpha,alpha);
}

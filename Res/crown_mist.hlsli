// AI_NAV_WATER_MIST. The water in the air that is too fine to see as drops
// (AI_NAV_WATER_DROPS): what a humidifier breathes out. It is thin, one always
// sees through it, it has no outline, no side and no shadow, it hardly falls,
// it spreads and is gone. It must never look like a cloud: so it is a single
// even light for each pixel, and never hides more than `mistMost` (`mistFoot`).
//
// All of it only adds up how dense it is and how far away, in two pictures of
// half the width, and is then lit once for each pixel. The cost follows from
// the screen and not from how much water flies.
static const float mistScale=2.;    // pixels of the screen per texel
static const float mistMost=.30,mistFoot=.55;   // at the foot of a large fall it is dense, as on every photograph
Texture2D<float4> mistDense:register(t13); // optical depth
Texture2D<float4> mistPlace:register(t14); // times: distance/64, how much of it stands at the foot of a fall, silt
struct MistVertex {
    float4 pos:SV_POSITION;
    float3 st:TEXCOORD0;                      // z: distance
    nointerpolation float4 dense:TEXCOORD1;   // optical depth, distance/64, silt, half its depth (m)
    nointerpolation float foot:TEXCOORD2;
};
MistVertex mistWisp(uint corner,float3 p,float size,float tau,float mud){
    MistVertex o=(MistVertex)0;
    o.pos=float4(0,0,0,1);
    float far=mul(VP,float4(p,1)).w;
    [branch]if(tau<=1.e-4||far<.3)return o;
    float2 st=waterQuadCorner(corner);
    o.pos=mul(VP,float4(p+unit(VP[0].xyz)*(size*st.x)+unit(VP[1].xyz)*(size*st.y),1));
    o.st=float3(st,o.pos.w);
    o.dense=float4(tau,far*(1./64.),mud,.7*size);
    return o;
}
// The finest drops stop in the air within a second and hang where they were
// torn off, while the others fly on. So the mist lags behind its parcel.
float3 mistStays(float3 p,float3 v,float age){
    float t=max(0,age-.25);
    return p-(v+float3(0,4.9*t,0))*t*.45;
}
// One wisp for every third parcel of the solver.
MistVertex MistTornVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    MistVertex none=(MistVertex)0;
    none.pos=float4(0,0,0,1);
    [branch]if(id>=6u||((water.Load(loftItem(extent.x*extent.y,min(instance,loftCapacity-1u)))>>21u)&3u))return none;
    float3 p,v;float age,cell,opacity,thread,stands,dense,mud;uint key,sub;
    if(!tornParcel(instance,p,v,age,cell,opacity,thread,key,sub,stands,dense,mud)||key%3u)return none;
    float size=cell*1.6+min(1.2,.8*age);
    return mistWisp((0x332100u>>(4u*id))&15u,mistStays(p,v,age),size,.010*min(8,stands)*opacity*smoothstep(.04,.4,age)*exp(-.9*age),mud);
}
MistVertex MistVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    MistVertex none=(MistVertex)0;
    none.pos=float4(0,0,0,1);
    float3 p,v;float age,reach,litres,mud;uint key,k=id/6u;
    if(!puffAt(instance,p,v,age,reach,litres,mud,key))return none;
    float many=min(float(puffGrains),1+litres*(1./40.));
    if(float(k)>=many)return none;
    key=randomBits(key*97u+k*7919u+29u);
    float3 off=float3(randomDrop(key+1u),randomDrop(key+2u),randomDrop(key+3u))*2-1;
    p+=off*(1.2*reach);
    float size=.5+.8*reach+min(1.4,.8*age);
    return mistWisp((0x332100u>>(4u*(id%6u)))&15u,mistStays(p,v,age),size,
        .025*saturate(litres*(1./6.))*saturate(many-k)*smoothstep(.04,.3,age)*exp(-.8*age),mud);
}
MistVertex MistCrestVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    MistVertex none=(MistVertex)0;
    none.pos=float4(0,0,0,1);
    float3 p,v;float age,litres,mud,stands;uint key,k;
    if(id>=6u||!crestAt(instance,0u,p,v,age,litres,mud,key,k,stands)||k||key%2u)return none;
    return mistWisp((0x332100u>>(4u*id))&15u,mistStays(p,v,age),.6+min(1.4,.8*age),.015*min(8,stands)*smoothstep(.04,.3,age)*exp(-.8*age),mud);
}
// AI_NAV_WATER_FOOT. Where a body of water comes down, drops leap up again from
// its foot, and the air that it drags along bursts out and takes the finest of
// them with it. For each three metres of such a fall `footDrops` drops and
// `footGrains` wisps of mist; how many follows from the power that comes down
// there, from 40 kW a metre on.
struct Foot {float3 p;float2 out2;float fast,high,much,silt;uint edge;};
bool footAt(uint instance,out Foot o){
    o=(Foot)0;
    if(instance>=drapeShown)return false;
    uint n=extent.x*extent.y,edge=water.Load(drapeList(n,instance)+12u),lo=0u,hi=drapeTall-1u;
    // The last row that is still over the water.
    [loop]while(hi-lo>1u){
        uint mid=(lo+hi)/2u,a=drapeAt(n,instance,mid,1u);
        if(f16tof32(water.Load(a+20u)>>16u)>-.5&&f16tof32(water.Load(a+44u)&65535u)>.3)lo=mid;else hi=mid;
    }
    Knot foot=knotAt(drapeAt(n,instance,lo,1u)),next=knotAt(drapeAt(n,instance,hi,1u));
    float fast=foot.speed,power=1000.*foot.half_*fast*fast*fast;
    o.edge=edge;o.fast=fast;o.high=fast*fast*(1./19.6);
    o.much=saturate((log2(max(1.,power))-15.3)*(1./7.));       // 40 kW to 5 MW a metre
    if(foot.inside<.2||lo==0u||foot.above>.8+.14*fast||o.much<=0||o.high<1)return false;
    float2 out2=next.inside>-.5?next.p.xz-foot.p.xz:0;
    o.out2=out2*rsqrt(max(1.e-4,dot(out2,out2)));
    o.p=foot.p-float3(0,foot.above,0);
    o.silt=smoothstep(.000041,.00095,foot.silt);
    return true;
}
MistVertex MistFootVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    MistVertex none=(MistVertex)0;
    none.pos=float4(0,0,0,1);
    Foot f;
    if(id>=6u*footGrains||!footAt(instance,f))return none;
    uint seed=randomBits(f.edge*31u+(id/6u)*7919u+3u);
    float span=(1.7+1.7*randomDrop(seed))*sqrt(clamp(.1*f.high,.3,3.)),beat=clock/span+randomDrop(seed+1u),phase=frac(beat),t=phase*span;
    seed=randomBits(seed+uint(int(floor(beat)))*0x01000193u);
    float3 p=f.p;
    float size=clamp(f.high*lerp(.07,.21,phase)*(.7+.6*randomDrop(seed+2u)),.5,6.);
    p.xz+=float2(-f.out2.y,f.out2.x)*((randomDrop(seed+3u)-.5)*1.2*pitch)+f.out2*(f.fast*.22*(.3+randomDrop(seed+4u))*(1-exp(-1.1*t)));
    p.y+=.3*size+.55*f.high*(.3+.7*randomDrop(seed+5u))*(1-exp(-1.2*t));
    float tau=.75*f.much*smoothstep(0.,.14,phase)*pow(1-phase,1.4)*(.5+randomDrop(seed+6u));
    MistVertex o=mistWisp((0x332100u>>(4u*(id%6u)))&15u,p,size,tau,f.silt);
    o.foot=1;
    return o;
}
// Each leaps from the foot, flies its way and falls back; then the next one.
DropVertex DropFootVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DropVertex none=(DropVertex)0;
    none.pos=float4(0,0,0,1);
    Foot f;
    if(!footAt(instance,f))return none;
    uint k=id/3u,seed=randomBits(f.edge*37u+k*7919u+11u);
    if(float(k)>=footDrops*f.much)return none;
    // Up with a third of the speed at which the water comes down, most with less.
    float lot=randomDrop(seed),up=f.fast*(.10+.34*lot*lot),span=2*up*(1./9.8);
    float beat=clock/span+randomDrop(seed+1u),t=frac(beat)*span;
    seed=randomBits(seed+uint(int(floor(beat)))*0x01000193u);
    float2 side=float2(-f.out2.y,f.out2.x);
    float3 v=float3(0,up*(.8+.2*randomDrop(seed+2u)),0);
    v.xz=f.out2*(f.fast*.30*(randomDrop(seed+3u)-.15))+side*(f.fast*.14*(randomDrop(seed+4u)-.5));
    float3 p=f.p;
    p.xz+=side*((randomDrop(seed+5u)-.5)*1.2*pitch)+f.out2*(.8*randomDrop(seed+6u));
    p+=v*t-float3(0,4.9*t*t,0);v.y-=9.8*t;
    return dropOf(id%3u,p,v,t,.35,1.5,2.,smoothstep(0.,.04,t)*smoothstep(0.,.1,span-t),f.silt,1,seed);
}
struct MistSplat {float4 dense:SV_Target0;float4 place:SV_Target1;};
MistSplat MistPS(MistVertex q){
    float fall=1-dot(q.st.xy,q.st.xy);
    clip(fall-.002);
    float room=depthAt(q.pos.xy*mistScale*screen.xy)-q.st.z;
    float tau=q.dense.x*fall*fall*saturate(.5+.5*room/q.dense.w);
    clip(tau-1.e-4);
    MistSplat o;
    o.dense=float4(tau,0,0,0);
    o.place=float4(q.dense.y,q.foot,q.dense.z,0)*tau;
    return o;
}
JetPixel ResolveMistPS(float4 pos:SV_POSITION){
    float2 uv=pos.xy*screen.xy;
    float dense=mistDense.SampleLevel(waterLinear,uv,0).x;
    clip(dense-.003);
    float4 place=mistPlace.SampleLevel(waterLinear,uv,0)/dense;
    float z=max(.3,64*place.x),room=depthAt(uv)-z;
    clip(room+1.5);
    float2 ndc=float2(2*uv.x-1,1-2*uv.y);
    float3 ray=VP[3].xyz+ndc.x*VP[0].xyz/dot(VP[0].xyz,VP[0].xyz)+ndc.y*VP[1].xyz/dot(VP[1].xyz,VP[1].xyz);
    float3 p=eye.xyz+ray*z;
    // From every side the same: the light of the sky, and that of the sun, most
    // of it straight on.
    float3 color=whiteWater(p,float3(0,1,0),.2)*lerp(1,float3(.92,.70,.44)*float3(1.19,1.07,1.04),place.z);
    float most=lerp(mistMost,mistFoot,saturate(place.y)),alpha=most*(1-exp(-dense/most));
    alpha*=saturate(.25+room*(1./2.4))*jetVeil(pos.xy,z)*smoothstep(.4,2.,z);
    clip(alpha-.004);
    JetPixel o;
    o.color=float4(color*alpha,alpha);
    o.z=saturate(screen.z+screen.w/max(.1,z));
    return o;
}

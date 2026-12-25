// Draw optical density, not a shiny sphere around every simulation point.
// Motion, age and projected area control the footprint. A drop may represent
// a cloud of atomised spray, but the parcel carries its water only once.
struct SprayVertex {
    float4 pos:SV_POSITION;
    float2 st:TEXCOORD0;
    nointerpolation float4 density:TEXCOORD1;
    nointerpolation float4 light:TEXCOORD2;
    nointerpolation float3 world:TEXCOORD3;
    nointerpolation float3 lens:TEXCOORD4;
};
SprayVertex SprayVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint offset=dropBase(extent.x*extent.y,waterFields&1u)+headerBytes+instance*dropBytes;
    float4 a=asfloat(water.Load4(offset));
    uint4 v=water.Load4(offset+16);
    float3 p=a.xyz,velocity=asfloat(v.xyz);
#if defined(CROWN_FLIP)
    [branch]if(a.w>.5*puffGone){SprayVertex gone=(SprayVertex)0;gone.pos=float4(0,0,0,1);return gone;}
#endif
    float2 st=waterQuadCorner(id);
    float seed=randomDrop(v.w+21),size=randomDrop(v.w+43);
    float4 center=mul(VP,float4(p,1));
    float metre=max(.0001,center.w*screen.y*1.11);
    float opacity=1;
    float3 delta;
    float phase=a.w;
    float kind=0;
    float3 lens=0;
    uint2 cell=uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent-1)));
    uint i=indexOf(cell);
    bool roof=coveredColumn(i)&&p.y>=roadSurface(i)-.10;
    float level=roof?roadSurface(i)+deckDepth(i):waterField(LEVEL,i);
    float d=roof?deckDepth(i):channelDepth(i);
    float mud=smoothstep(.000041,.00095,waterField((roof?SILT_OVER:SILT)+(waterFields&1u),i)/max(.03,d));
    float churn=f16tof32((readBits(FOAM,i)>>(roof?16u:0u))&65535u);
    if(a.w<0){
        float life=.44+1.16*randomDrop(v.w+7);
        phase=saturate(1+a.w/life);
        kind=2;
        uint slope=readBits(roof?SLOPE_HIGH:SLOPE_LOW,i);
        float2 gradient=f16tof32(uint2(slope&65535u,slope>>16u));
        float2 dir=normalize(velocity.xz+float2(.0001,.002));
        float width=(.27+.51*size)*(.7+phase);
        float scale=width*(1.34+min(1.42,length(velocity.xz)*.124));
        float2 xz=st.y*dir*scale+float2(dir.y,-dir.x)*st.x*width;
        delta=float3(xz.x,dot(gradient,xz),xz.y);
#if defined(CROWN_FLIP)
        width*=1-swellCover(p.xz);             // the base has its own foam there
#endif
        opacity=(.16+.18*churn)*(1-smoothstep(.14,1,phase))*smoothstep(.36,1.8,width/metre);
    }else{
        float3 right=unit(VP[0].xyz),up=unit(VP[1].xyz);
        float2 speed=float2(dot(right,velocity),dot(up,velocity));
        float2 along=normalize(speed+float2(.002,.004));
        float2 side=float2(-along.y,along.x);
        float rise=smoothstep(.0,.038,a.w);
        float loose=smoothstep(.04,1.2,p.y-level);
        // A minority of visible parcels form narrow streaks in the
        // view-plane direction of motion. Fine spray scatters as a plume.
        uint group=v.w>>30u;
        // The dense vertical core already contributes optical density.
        // Its free-edge and leak companions are separate visible paths.
        bool trailing=group==1u&&(v.w&0x20000000u)!=0;
        if(group==1u)rise*=trailing?.97:0;
        bool filament=group==2u||group==1u;
        float w=filament?.009+.022*size*size:.007+.035*size*size*size;
        if(trailing)w=.012+.028*size*size;
        float generation=group==2u?float((v.w>>28u)&3u):0.;
        w*=rcp(1.+.59*generation);
        float stretch=w+min(.41,(filament?.015:.008)*length(speed));
        opacity=(.45+.44*size)/(1.+.45*generation)*saturate(w/(.73*metre))*(.46+.54*loose)*rise;
        w=max(w,.63*metre);
        float len=max(1.45*w,stretch);
        lens=float3(side,saturate(w/metre-1.));
        if(trailing&&seed<.17){
            kind=1;
            w=(.081+.24*size)*(.63+min(1.4,2.1*a.w));
            len=w*(1.31+.65*size)+.017*length(speed);
            opacity=.24*rise*(1.-smoothstep(.35,1.34,a.w));
        }else if(group==3u||(!filament&&seed<.41)){
            kind=1;
            w=(.56+.89*size)*(.42+min(1.16,1.54*a.w));
            len=w*(1.06+.72*seed)+.021*length(speed);
            opacity=(.084+.062*seed)*rise*(1-smoothstep(.14,1.31,a.w))*(.60+.41*churn);
        }
        float2 q=side*(w*st.x)+along*(len*st.y);
        delta=right*q.x+up*q.y;
    }
    float3 tint=lerp(float3(.62,.81,.83),float3(.71,.526,.314),mud*.82);
    SprayVertex o;
#if defined(CROWN_FLIP)
    // What is in the air is drawn as drops (AI_NAV_WATER_DROPS).
    [branch]if(a.w>=0){o=(SprayVertex)0;o.pos=float4(0,0,0,1);return o;}
#endif
    o.pos=mul(VP,float4(p+delta,1));
    o.st=st;
    o.density=float4(phase,kind,seed,opacity*smoothstep(.93,4,center.w));
    o.light=float4(tint,metre);
    o.world=p;
    o.lens=lens;
    return o;
}
[earlydepthstencil]
float4 SprayPS(SprayVertex q):SV_Target{
    float2 uv=q.st;
    float seed=q.density.z,phase=q.density.x;
    float alpha=q.density.w;
    float envelope;
    [branch]if(q.density.y>.5){
        float2 u=uv+float2(seed*39,seed*73-phase*.52);
        float broad=noise2(u*1.63);
        float mid=noise2(u*4.66+broad*.76);
        float grain=noise2(u*11.8+mid*.73);
        float field=.48*broad+.37*mid+.15*grain;
        float r2=dot(uv,uv);
        float falloff=saturate(1-r2);
        // Soft density at the fringe of the spray. Rafts of foam erode
        // into filaments with open water in between.
        envelope=falloff*smoothstep(.20,.74,field+.20*falloff);
        if(q.density.y>1.5){
            float lace=smoothstep(.46,.70,field+.09*falloff-.128*phase);
            envelope=falloff*(.065+.935*lace)*(.69+.47*grain);
        }
    }else{
        float taper=saturate(.74+uv.y*.29);
        float x=uv.x+(seed-.5)*.24*uv.y;
        envelope=saturate(1-abs(x)/taper)*saturate(1-uv.y*uv.y);
    }
    float z=viewZ(q.pos);
    float soft=saturate((depthAt(q.pos.xy*screen.xy)-z)/max(.18,1.6*q.light.w));
    float weight=1-exp(-1.52*alpha*envelope*soft);
    float forward=saturate(dot(unit(q.world-eye.xyz),unit(sun.xyz)));
    float illumination=.91+.38*forward*forward;
    float3 color=q.light.rgb*illumination;
#if defined(CROWN_FLIP)
    {   // Lit like the spray of the particle water (crown_torn.hlsli).
        float3 n=unit(uv.x*unit(VP[0].xyz)+abs(uv.y)*unit(VP[1].xyz)+unit(eye.xyz-q.world)*sqrt(saturate(1-dot(uv,uv))));
        color=q.light.rgb*float3(1.47,1.18,1.17)*whiteWater(q.world,n,saturate(2*weight));
    }
#endif
    // Resolve only drops that span several pixels. The subpixel population
    // uses area-weighted glints. No extra ray march or full-frame copy.
    [branch]if(q.density.y<.5&&q.lens.z>.01&&envelope>.01){
        float2 radial=q.lens.xy*uv.x+float2(q.lens.y,-q.lens.x)*uv.y;
        float nz=sqrt(saturate(1.-dot(uv,uv)));
        float3 v=unit(eye.xyz-q.world);
        float3 n=unit(v*nz+radial.x*unit(VP[0].xyz)+radial.y*unit(VP[1].xyz));
        float3 ray=refract(-v,n,.7502);
        float3 rem=ray+v;
        float2 tex=q.pos.xy*screen.xy;
        float2 offset=float2(dot(rem,unit(VP[0].xyz)),-dot(rem,unit(VP[1].xyz)));
        float2 bent=tex+offset*min(.012,.18/max(z,1.));
        float3 clear=opaqueImage.SampleLevel(waterLinear,bent,0).rgb;
        float3 sky=skyProbe.SampleLevel(waterLinear,reflect(-v,n),1.2).rgb;
        float edge=1.-saturate(dot(n,v));
        float f=.021+.979*edge*edge*edge*edge*edge;
        float3 lens=lerp(clear*.89+.11*color,sky,f);
        lens+=sunColor*pow(saturate(dot(n,unit(unit(sun.xyz)+v))),39.)*.38;
        color=lerp(color,lens,q.lens.z*.87*smoothstep(.09,1.,depthAt(bent)-z));
        weight*=.65+.35*f;
    }
#if defined(CROWN_FLIP)
    weight*=jetVeil(q.pos.xy,z);
#endif
    return float4(color*weight,weight);
}

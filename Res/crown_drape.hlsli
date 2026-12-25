// AI_NAV_WATER_DRAPE. Bodies of water that fall (test build). The lake itself
// bends over the edge: one surface through all that has left it in the last
// four seconds (Drape in physics_nappe.hlsl).
//
// What photographs of such falls show (Niagara, Iguazu, a dam that is run
// over; WATER_REFERENCE_CN.md): green glass is only the first few metres. The
// water comes down in stout ribs that stand out, with dark furrows between
// them; each rib is a heap of lumps, twice as long as wide, that fall with it.
// It is white by a quarter to a half of the way, and white on pale green, not
// on dark blue. So all of that is shape here (drapeRelief): the corners of a
// fine mesh stand out by it, the light falls on its slopes, and its height
// says where the air is. There is no picture of streaks laid over it any more:
// thin white lines on a smooth blue sheet were a cartoon of water.
struct DrapeVertex {
    float4 pos:SV_POSITION;
    float3 p:TEXCOORD0;
    float3 n:TEXCOORD1;
    float4 way:TEXCOORD2;    // place on the edge (m), moment of leaving, seconds since, metres fallen
    float4 body:TEXCOORD3;   // thickness (m), metres fallen for its flow, how far inside, how much a body
    float4 more:TEXCOORD4;   // silt, height over what it falls into, speed, 1 on the outer face
    float3 along:TEXCOORD5;  // how the place on the edge grows over the surface (1/m)
    float3 later:TEXCOORD6;  // and the moment of leaving (s/m)
};
// AI_NAV_WATER_JOINT. How far the first row is from the edge of the lake's own
// mesh, waves and all. It shifts by that much, and what left before by less
// and less, so there is no seam between them to be seen.
struct Rim {float3 p,first;float4 more;float2 wave,slope;};
Rim rimAt(uint j,uint c){
    Rim o=(Rim)0;
    uint n=extent.x*extent.y,edge=water.Load(drapeList(n,j)+12u),i=(edge>>2u)&0xffffffu;
    int2 xy=int2(i%extent.x,i/extent.x),dir=(edge&1u)?int2(0,1):int2(1,0),along=(edge&1u)?int2(1,0):int2(0,1);
    if(edge&2u)dir=-dir;
    uint up=!(edge&0x04000000u)&&deckDepth(i)>0?1u:0u;
    Flood rim=sheetVertex(xy,i,up,dir+along*(int(c)-1),0,0,0);
    uint a=drapeAt(n,j,0u,c);
    uint4 x=water.Load4(a),y=water.Load4(a+16u);
    o.first=asfloat(x.xyz)+float3(f16tof32(y.x&65535u),f16tof32(y.x>>16u),f16tof32(y.y&65535u))*f16tof32(x.w>>16u)+float3(0,f16tof32(x.w&65535u),0);
    o.p=rim.shore.y<.05?o.first:rim.p;o.wave=rim.shore.y<.05?0:rim.wave;o.more=float4(rim.flow.xy,rim.shore.y,0);o.slope=rim.slope.xy;
    return o;
}
float3 jointOf(Rim a,Rim b,float x){
    float3 p=lerp(a.p,b.p,x);
    float2 wave=lerp(a.wave,b.wave,x);
    float4 more=lerp(a.more,b.more,x);
    float h=roundRise(a.p,a.slope,b.p,b.slope,b.p,b.slope,float3(1-x,x,0),p,more.z)*wave.y;
    p.y+=h;p.y+=waveRise(p,wave,more.xy,more.z+h);
    return clamp(p-lerp(a.first,b.first,x),-float3(pitch,4,pitch),float3(pitch,4,pitch));
}
#define DRAPE_MIX(f) lerp(lerp(k[0].f,k[1].f,w.x),lerp(k[2].f,k[3].f,w.x),w.y)
float drapeAge(Knot k[4],float2 w){return DRAPE_MIX(age);}
// A point of the surface between four knots, `w` across and down; `joint` is how
// far the edge of the lake is from the first row there (AI_NAV_WATER_JOINT).
DrapeVertex drapePoint(Knot k[4],float2 w,bool outer,float3 joint){
    DrapeVertex o=(DrapeVertex)0;
    float3 normal=unit(DRAPE_MIX(n));
    float half_=DRAPE_MIX(half_),rise=DRAPE_MIX(rise),age=DRAPE_MIX(age),speed=DRAPE_MIX(speed),inside=DRAPE_MIX(inside),moment=DRAPE_MIX(moment);
    float fell=4.9*age*age+.1*speed*age;
    o.p=DRAPE_MIX(p)+normal*(outer?half_:-half_)+float3(0,outer?rise:0,0);
    float2 at=float2(lerp(lerp(drapePlace(k[0].from),drapePlace(k[1].from),w.x),lerp(drapePlace(k[2].from),drapePlace(k[3].from),w.x),w.y),moment);
    [branch]if(outer){
        float melt=1-smoothstep(0.,.75,age);
        o.p+=joint*(melt*melt);
        // No deeper into it than it is thick.
        o.p+=normal*(max(-.8*half_,drapeHigh(at,age,fell))*saturate(1.6*inside));
    }
    o.n=outer?normal:-normal;
    // Which way both grow: from the points themselves, so that it is smooth.
    float3 aside=lerp(k[1].p-k[0].p,k[3].p-k[2].p,w.y),back=lerp(k[0].p-k[2].p,k[1].p-k[3].p,w.x);
    float wide=drapePlace(lerp(k[1].from-k[0].from,k[3].from-k[2].from,w.y)),long_=max(1.e-3,k[0].moment-k[2].moment);
    aside-=normal*dot(aside,normal);back-=normal*dot(back,normal);
    o.along=aside*(wide/max(.01,dot(aside,aside)));
    o.later=back*(long_/max(1.e-5,dot(back,back)));
    float far_=dot(o.later,o.later);
    o.later*=min(1,.5*rsqrt(max(1.e-8,far_)));
    o.way=float4(at,age,fell);
    o.body=float4(2*half_+rise,DRAPE_MIX(far),inside,DRAPE_MIX(bulk));
    o.more=float4(smoothstep(-14.4,-7.8,log2(max(1.e-6,DRAPE_MIX(silt)))),DRAPE_MIX(above),speed,outer?1:0);
    o.pos=mul(VP,float4(o.p,1));
    return o;
}
DrapeVertex DrapeVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DrapeVertex o=(DrapeVertex)0;
    o.pos=float4(0,0,0,1);
    uint n=extent.x*extent.y,word=water.Load(drapeStrip(n,instance)),j=word&0xffffu;
    // Its outer face in fine squares, its back in one for each.
    const uint fine=drapeAcross*drapeDown;
    bool outer=id<96u*fine;
    if(!outer)id-=96u*fine;
    uint small=id/6u,corner=id%6u,quad=outer?small/fine:small,part=outer?small%fine:0u;
    uint row=(word>>16u)+(quad>>1u),c=quad&1u;
    if(row+1u>=drapeTall)return o;
    static const uint2 corners[6]={uint2(0,0),uint2(1,0),uint2(0,1),uint2(1,0),uint2(1,1),uint2(0,1)};
    Knot k[4];
    [unroll]for(uint e=0;e<4u;++e){
        k[e]=knotAt(drapeAt(n,j,row+(e>>1u),c+(e&1u)));
        if(k[e].inside<-.5)return o;
    }
    float2 w=outer?(float2(part%drapeAcross,part/drapeAcross)+corners[corner])/float2(drapeAcross,drapeDown):float2(corners[corner]);
    float3 joint=0;
    [branch]if(outer&&drapeAge(k,w)<.75)joint=jointOf(rimAt(j,c),rimAt(j,c+1u),w.x);
    return drapePoint(k,w,outer,joint);
}
float4 DrapePS(DrapeVertex q):SV_Target{
    float3 p=q.p,dx=ddx(p),dy=ddy(p),v=unit(eye.xyz-p),light=unit(sun.xyz),n=unit(q.n);
    if(dot(n,v)<-.05)n=-n; // through a rag of its face one sees its back
    // Around a corner of the lake its points know less than its triangles: a face
    // that stood upright mirrored the horizon like a floor, a white post.
    float3 flat4=cross(dy,dx);
    flat4*=rsqrt(max(1.e-20,dot(flat4,flat4)));
    flat4*=dot(flat4,v)<0?-1:1;
    float folded=smoothstep(.85,.45,dot(n,flat4));
    float3 before=n;
    n=unit(lerp(n,flat4,folded));
    float2 uv=q.pos.xy*screen.xy;
    float eyeZ=viewZ(q.pos),mud=q.more.x,far=q.body.y,room=q.body.z;
    float4 r=drapeRelief(q.way.xy,q.way.z,q.way.w,float2(length(float2(ddx(q.way.x),ddy(q.way.x))),length(float2(ddx(q.way.y),ddy(q.way.y)))));
    float tone=r.w;
    // What there is of it: nothing at the ends, in shreds just before, and
    // further down than it holds together it opens between the ribs.
    float cover=smoothstep(-.3,.3,2.7*room-1.05+.8*tone*saturate(5*room)*saturate(1.2-room));
    cover*=lerp(1,smoothstep(-1.7,.1,tone),.8*smoothstep(1.1,2.6,far));
    cover*=smoothstep(-.7,.7,3.4*q.body.w-1.+.8*tone*(1-q.body.w));
    float above=q.more.y+.25*tone;
    cover*=smoothstep(-.35,.25,above)*smoothstep(0,.35,depthAt(uv)-eyeZ)*smoothstep(.2,1.2,eyeZ);
    clip(cover-.06);
    float3 slope=r.y*q.along+r.z*q.later;
    n=unit(n-slope*min(1,1.5*rsqrt(max(1.e-6,dot(slope,slope)))));
    float facing=saturate(dot(unit(lerp(n,before,folded)),light));
    float shade=lerp(1,Shadow(p+.12*q.n,dx,dy,eyeZ),saturate(sun.w));
    // Air. It is drawn in from the first metres on, first where the water
    // stands out, last in the furrows; before it is white it is milky.
    float land=smoothstep(3.2,.2,above)*smoothstep(.3,1.,q.way.z),end=(1-smoothstep(.15,.95,room))*exp(-1.1*q.body.x);
    float air=saturate(max(max((far-.015)*(1./.42),.5*end),land));
    float level=lerp(2.6,-2.4,pow(air,.7)),white=smoothstep(level-.9,level+.9,tone)*saturate(12*air),milk=saturate(1.7*air);
    // The same water as in the lake (WaterPS). It is churned through, and light
    // goes further in it than it is thick.
    float thick=q.body.x,path4=(.25+2.2*thick)/max(.35,abs(dot(unit(q.n),v)));
    float3 pass4=exp(-lerp(float3(.31,.092,.058),float3(.72,1.07,1.54),mud)*path4*1.7);
    float2 through=uv+float2(dot(n,unit(VP[0].xyz)),-dot(n,unit(VP[1].xyz)))*min(.02,(.12*thick+.03)/max(.5,eyeZ));
    if(depthAt(through)<eyeZ)through=uv;
    float3 lake=lerp(float3(.018,.182,.218),float3(.34,.167,.058),mud)*(float3(.39,.50,.65)*lerp(.75,1.,q.more.w)+.28*sunColor*facing*shade);
    lake+=lerp(float3(.02,.20,.19),float3(.26,.15,.06),mud)*exp(-1.1*thick)*(.10+.16*sunColor*shade);
    float3 color=opaqueImage.SampleLevel(waterLinear,through,0).rgb*pass4+lake*(1-pass4);
    // Light in a furrow has come from its two sides.
    float3 foam=whiteWater(p,n,1)*lerp(.62,1.06,smoothstep(-1.5,1.3,tone))*lerp(1,float3(.92,.70,.44)*float3(1.19,1.07,1.04),mud);
    color=lerp(color,foam*lerp(float3(.42,.76,.74),float3(.86,.80,.70),mud),.88*milk);
    float g=1-saturate(dot(n,v)),g2=g*g,mirror=(.02+.98*g2*g2*g*lerp(.75,.2,air))*(1-white);
    color=lerp(color,skyProbe.SampleLevel(waterLinear,float3(1,0,1)*reflect(-v,n)+float3(0,abs(reflect(-v,n).y)+.02,0),1.2+1.8*air).rgb,min(.75,mirror+.02*(1-white)));
    float shine=lerp(110.,24.,air);
    // Such a face only closes a step of the mesh. No water stands there so flat
    // that it could mirror the sun: it flashed up as a white pane.
    color+=sunColor*shade*(1-folded)*(1-.85*white)*(.0024*(shine+8))*pow(saturate(dot(n,unit(light+v))),shine);
    color=lerp(color,foam,.96*white);
    float film=1-exp(-16.*q.body.x*exp(.5*tone));
    float alpha=cover*(1-(1-film)*(1-white));
    [branch]if(waterFields&dyeDebug)color=lerp(float3(.042,.157,.37),float3(1.3,.45,.015),saturate(3*sqrt(mud)));
    clip(alpha-.05);
    return float4(max(0,color)*alpha,alpha);
}

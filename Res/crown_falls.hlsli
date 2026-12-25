// AI_NAV_PHYSICS_WATER. Oriented volume splats for finite flight intervals.
// Project the three axes of the liquid core onto a view ray, solve the
// ellipsoid chord, and accumulate a continuous surface and optical thickness.
// A quad only bounds the rays to test. The stream has no flat quad faces.
#include "../Physics/PhysicsWaterJets.h"
#if defined(CROWN_FLIP)
#define JetFront float4    // (depth, 1, the point of the lip it left) * weight
static const float jetScale=2.; // pixels of the screen per texel
#else
#define JetFront float2
static const float jetScale=2.;
#endif
Texture2D<JetFront> jetDepth:register(t8);
Texture2D<float4> jetDensity:register(t9);
struct FallVertex {
    float4 pos:SV_POSITION;
    float2 uv:TEXCOORD0;
    nointerpolation float4 ray:TEXCOORD1;
    nointerpolation float4 material:TEXCOORD2;
    float4 channel:TEXCOORD3; // lip XZ, flight time, optical air moment
    nointerpolation float4 breakup:TEXCOORD4;
    float2 local:TEXCOORD5;
#if defined(CROWN_FLIP)
#endif
    float4 corners:SV_ClipDistance0;
};
FallVertex FallVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    FallVertex o=(FallVertex)0;
    uint offset=fallBase(extent.x*extent.y,waterFields&1u)+fallHeaderBytes+instance*fallBytes;
    uint4 a=water.Load4(offset),c=water.Load4(offset+32);
    float4 b=asfloat(water.Load4(offset+16)),d=asfloat(water.Load4(offset+48));
    float3 p=asfloat(a.xyz),v=b.xyz;
    float age=b.w,period=asfloat(c.z),depth=max(0,asfloat(c.y)-p.y);
    uint edge=c.w&3u;
    bool crest=(c.w&0xc0000000u)!=0;
    bool spout=isColumn(c.w);
    bool seep=(c.w>>28u)==3u;
    bool fan=(c.w&0x40000000u)!=0;
    float2 dir=edge==0?float2(1,0):edge==1?float2(0,1):edge==2?float2(-1,0):float2(0,-1);
    float3 axis=float3(-dir.y,0,dir.x);
    if(fan&&dot(v.xz,v.xz)>.01)axis=unit(float3(-v.z,0,v.x));
    float speed=max(.17,length(v));
    float volume=float(a.w)*fallUnit;
    float area=volume/(period*speed);
    float2 shape=unpackValues(asuint(d.x));
    bool deflected=(c.w>>26u)<2u&&shape.x<0.;
    float agitation=shape.y;
    float breakup=saturate(.76*smoothstep(1.1,10.,depth/max(.34,d.z))+agitation);
    float width=JetHalfWidth(pitch,area,saturate(shape.x*1.66));
    width+=min(.42,pitch*.19*agitation);
    float radius=min(.58*d.z,area/(3.14159265*max(.01,width)));
    float3 along=unit(v+float3(.001,-.001,.001));
    float3 up=cross(axis,along);
    if(dot(up,up)<.0001)up=cross(float3(0,1,0),along);
    up=unit(up);
    float3 across=cross(along,up);
    // Overlap the kernel supports in time. Normalising by the kernel
    // volume keeps absorbance independent of the number of substeps.
    float len=period*speed*.96+min(.91,.32*radius+.11+.27*breakup);
    // A neighbouring face is a sample of a continuous sheet. At one
    // cell per outlet a hard-edged ellipsoid scallops every 3 m. Give
    // the kernel one face of support on either side, projected onto the
    // normal section. Leave a solitary outlet round.
    float continuity=saturate(shape.x*1.35);
    float transverse=length(cross(axis,along));
    float widthFilter=lerp(1.17,1.88,continuity);
    float3 extent3=float3(max(.082,width)*widthFilter,max(.062,radius*1.04+.12*breakup),len);
    extent3.x*=lerp(1.,clamp(transverse,.63,1.),continuity);
    // Cover the adjacent interval and adjacent emitter with overlapping
    // supports, without changing the integrated volume. A crest stretches
    // into a fan as it breaks. Use a finite thickness even near the apex.
    bool overflow=!crest&&!spout&&!seep&&!deflected;
    float far=1;
#if defined(CROWN_FLIP)
    // Thrown up by a wave: it flies as spray (MistCrestVS). Drawn as a fall it
    // was a curtain of upright hair with straight edges over the cliff.
    [branch]if(crest){o.pos=float4(0,0,0,1);return o;}
    // AI_NAV_WATER_BRINK: near the view it is divided into its streams.
    if(overflow&&c.w<0x08000000u)far=1-nappeNear(distance(p,eye.xyz));
    [branch]if(far<=.002){o.pos=float4(0,0,0,1);return o;}
#endif
    JetSkin skin=(JetSkin)0;
    float split=spout?1.-smoothstep(-.17,.29,v.y/max(.1,shape.x)):0;
    float sheet=0,dispersed=0;
    if(deflected){
        // The exiting jet is no longer fed along the lip. Its fan
        // speed and elapsed time since impact set the mixing length.
        // Integrate a bundle of fine filaments about each real ray.
        float seconds=max(0.,age+1.+shape.x);
        float scale=pow(max(.00003,volume),.333333);
        float growth=seconds*d.z;
        dispersed=smoothstep(0.,max(.12,scale),growth);
        float radiusFan=.078+.78*scale+min(.38*pitch,.21*growth);
        extent3=float3(radiusFan,.61*radiusFan,.16+1.3*period*speed+1.22*radiusFan);
    }else if(seep){
        // Sub-cell outlet: the section is set by the actual discharge,
        // not by a full grid face. Stretch down the ballistic tangent.
        float core=sqrt(area*.3183099);
        skin=JetEnvelope(pitch,length(v.xz),age,core,agitation);
        // Broaden the mixing layer, conserving the packet's integral.
        // The actual trajectory and contact remain in the solver.
        float r=.033+1.27*core+min(.59*core,.32*skin.spread);
        extent3=float3(r,r*.91,.129+period*speed*1.5+.43*r);
    }else if(spout){
        // For the rising core integrate connected samples of Q / v.
        // Near the turning point use the finite packet volume, then
        // thinner, stretched ligaments along each falling velocity.
        float scale=pow(max(.00003,volume),.333333);
        float radius0=sqrt(volume/(3.14159265*max(.066,period*speed)));
        float r=.078+min(1.34*scale,1.58*radius0);
        float axial=1.46*period*speed+.22+scale*.82;
        // Entrained air near the foot broadens the neck. At the
        // tip support separates into narrow velocity-aligned threads.
        r*=1.+.32*(1.-smoothstep(.04,.57,age));
        float rain=split*smoothstep(2.,11.,speed);
        extent3=float3(r*(1.+.15*split-.66*rain),r*(1.-.51*split),axial*(1.+.38*rain));
    }else if(crest){
        float spread=smoothstep(.04,1.25,age);
        float diameter=pow(max(.00003,volume),.333333);
        float jet=length(v)*period;
        float fine=smoothstep(.006,.27,volume);
        // This support is an integration domain, not the silhouette
        // of a drop. Air is entrained while the ligament is stretching.
        float patch=fan?.21:.51;
        extent3.x=patch+diameter*(1.32+.69*spread)+(fan?.032:.19)*pitch*fine;
        extent3.y=.102+diameter*(.48+.43*spread);
        extent3.z=.31+min(1.69,jet*1.35)+diameter*(1.16+.55*spread);
        extent3.xz*=1.+.18*agitation;
        if(fan){
            // The same launch velocity that produced the ballistic path
            // gives its fraction of ascent. Fine sheets and disturbed
            // parcels perforate first. Broaden tangent support and narrow
            // the normal before normalising the optical volume below.
            float phase=1.-v.y/max(.1,shape.x);
            sheet=1.-smoothstep(.19,.89,phase+.38*agitation+.14*(1.-fine));
            float3 span=float3(.39+1.73*diameter+.097*pitch,
                                .053+diameter*.246,
                                .35+min(1.75,jet*1.56)+diameter*1.85);
            extent3=lerp(extent3,span,sheet);
        }
    }else{
        // The clear section is tied to discharge. Its outer mixing zone
        // spreads as the jet accelerates, before normalising the volume.
        skin=JetEnvelope(pitch,length(v.xz),age,radius,agitation);
        extent3.z+=min(.98,.40*radius+.42*breakup+.21*continuity);
        extent3.x*=1.+.16*continuity;
        extent3.y+=.13*continuity+.09*breakup;
        // Existing face reconstruction already covers both margins of
        // a wide sheet. Fill only the missing part. A thin streak samples
        // the mixing region rather than covering every pixel in it.
        float spread=min(skin.spread,.093+1.66*radius);
        extent3.x+=min(.54*width,1.27*spread)*(1.-continuity);
        extent3.y=max(extent3.y,radius+1.27*spread);
        // Displace these small filament samples across the remaining
        // envelope, correlated in discharge time and along the lip.
        float2 shift;
        float2 origin=p.xz-v.xz*age;
        sincos(dot(origin,float2(1.17,1.91))+7.32*(clock-age),shift.x,shift.y);
        p+=(across*shift.x+up*shift.y)*(.54*(skin.spread-spread));
    }
    float fill=volume/max(.00001,4.1887902*extent3.x*extent3.y*extent3.z);
    float3x3 axes=float3x3(across,up,along);
    float4 centre=mul(VP,float4(p,1));
    float3 cx=mul(axes,VP[0].xyz)*extent3;
    float3 cy=mul(axes,VP[1].xyz)*extent3;
    float3 cz=mul(axes,VP[3].xyz)*extent3;
#if defined(CROWN_FLIP)
    // An ellipsoid beside the lens, outside the view, has a depth near zero.
    // The differential below would spread it over the whole picture: a faint
    // veil, yet nearer than all other water, so that it took the surface
    // depth of every pixel. Leave out what lies beyond a side of the view.
    if(any(centre.w+float4(centre.x,-centre.x,centre.y,-centre.y)<
           -float4(length(cz+cx),length(cz-cx),length(cz+cy),length(cz-cy)))||centre.w<.5){
        o.pos=float4(0,0,0,1);
        return o;
    }
#endif
    // Perspective differential. Orthogonalise in unit-ball space so
    // the remaining axis is precisely the depth along this viewing ray.
    cx-=cz*centre.x/max(1.,centre.w);
    cy-=cz*centre.y/max(1.,centre.w);
    float3 u=unit(cx);
    float3 w=unit(cross(cx,cy));
    float3 t=cross(w,u);
#if defined(CROWN_FLIP)
    // As deep as it is far away, it is all around the lens: no longer an
    // ellipse in the picture, only a blur over everything else.
    float around=smoothstep(1.05,1.9,centre.w/max(.1,length(cz)));
#endif
    float2 st=waterQuadCorner(id);
    // The support is a disk in this basis. Its four diagonal tangents
    // discard just the quad corners, before fragment shading and blending.
    // Keep a small rounding margin outside the analytic contour.
    float2 diag=float2(st.x+st.y,st.x-st.y);
    o.corners=1.415+float4(diag,-diag);
    float3 r=u*st.x+t*st.y;
    o.pos=centre;
    o.pos.xy+=float2(dot(cx,r),dot(cy,r));
    o.uv=st;
    o.ray=float4(dot(cz,u),dot(cz,t),centre.w,abs(dot(cz,w)));
    float mud=smoothstep(.000041,.00095,asfloat(c.x));
    // The short path across the fine core transmits much more light
    // than the deep pool feeding it, even for the same concentration.
    if(seep)mud*=lerp(.38,.92,saturate(1.82*sqrt(area)));
    // Transport a continuous coordinate with this discharge interval.
    // Interpolate across the emitter and along the trajectory inside
    // the splat. A ray sees the volume-weighted coordinate, independent
    // of which endcap happens to be the nearest one.
    float2 section=p.xz+across.xz*(extent3.x*r.x);
    float delay=clamp(extent3.z/max(1.,speed),0,.12)*r.z;
    float flight=age+delay;
    float air=crest?2.+min(age,4.):min(flight,1.46);
    if(fan)air=lerp(air,.27+.58*agitation,sheet);
    if(spout)air=lerp(.62+min(air,.7),3.78,split);
    if(seep)air=.32+.72*skin.mixed;
    if(deflected)air=1.62+1.1*dispersed;
    if(overflow){
        section+=up.xz*(extent3.y*r.y);
        air=.075+1.24*skin.mixed;
    }
    // Do not clamp flight to the maximum air value. Otherwise all
    // distant parts of a long waterfall sample the same instant.
    o.channel=float4(section-v.xz*age,overflow?flight:air,air);
    o.material=float4(1,(waterFields&dyeDebug)?d.y:mud,1,1)*min(2.,fill)*smoothstep(.8,3.,centre.w);
#if defined(CROWN_FLIP)
    o.material*=around*far;
#endif
    float2 seed=float2(randomDrop(c.w^asuint(d.w)),randomDrop(743u*c.w+asuint(d.w)));
    float scatter=crest?smoothstep(.035,.87,age)*.76+.24:0;
    if(fan)scatter*=1.-sheet;
    if(spout)scatter=split;
    o.breakup=float4(seed*139.,scatter,spout?2.+saturate(speed*.052):(fan?1.:0.));
    if(deflected)o.breakup=float4(seed*139.,.31+.69*dispersed,2.+saturate(speed*.052));
#if defined(CROWN_FLIP)
#endif
#if defined(CROWN_FLIP)
    if(overflow)o.breakup=float4(.12,0,skin.mixed,-1.);
#else
    if(overflow)o.breakup=float4(0,0,skin.mixed,-1.);
#endif
    if(seep){
        // Remove the projected axial component before assigning transverse
        // coordinates. Otherwise every packet restarts its texture where its
        // silhouette intersects the next, like a stack of narrow rings.
        float2 projection=float2(u.z,t.z);
        float inv=rcp(max(.12,dot(projection,projection)));
        float offsetTime=clamp(r.z*inv*extent3.z/max(1.,speed),-.17,.17);
        float acrossJet=dot(st,float2(projection.y,-projection.x))*sqrt(inv);
        float2 source=29.*float2(randomDrop(c.w),randomDrop(c.w+97u));
        o.channel.xyz=float3(source+float2(1.61,-.37)*acrossJet,age+offsetTime);
        o.breakup=float4(extent3.x,0.,skin.mixed,-2.);
    }
    float2 tangent=normalize(float2(dot(u,float3(0,0,1)),dot(t,float3(0,0,1)))+.00001);
    o.local=float2(dot(st,float2(tangent.y,-tangent.x))*extent3.x,dot(st,tangent)*extent3.z);
    return o;
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_BRINK. One stream of a packet, near the view: the same kind of
// soft volume, in the same picture. FallPS adds both up, so that one becomes
// the other with the distance and nothing changes but how fine it is.
FallVertex ShedVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    FallVertex o=(FallVertex)0;
    o.pos=float4(0,0,0,1);
    [branch]if(instance>=shedCapacity)return o;
    uint offset=shedParcel(extent.x*extent.y,instance);
    float4 a=asfloat(water.Load4(offset)),b=asfloat(water.Load4(offset+16u));
    uint4 c=water.Load4(offset+32u);
    float3 p=a.xyz,v=b.xyz,extent3=float3(f16tof32(c.z&65535u),f16tof32(c.z>>16u),f16tof32(c.w&65535u));
    float mixed=f16tof32(c.w>>16u);
    float3 along=unit(v+float3(.001,-.001,.001)),across=unit(cross(float3(0,1,0),along)+float3(1.e-4,0,0));
    float3 up=cross(across,along);
    across=cross(along,up);
    float fill=a.w/max(.00001,4.1887902*extent3.x*extent3.y*extent3.z);
    float3x3 axes=float3x3(across,up,along);
    float4 centre=mul(VP,float4(p,1));
    float3 cx=mul(axes,VP[0].xyz)*extent3,cy=mul(axes,VP[1].xyz)*extent3,cz=mul(axes,VP[3].xyz)*extent3;
    [branch]if(centre.w<.4||any(centre.w+float4(centre.x,-centre.x,centre.y,-centre.y)<
           -float4(length(cz+cx),length(cz-cx),length(cz+cy),length(cz-cy))))return o;
    cx-=cz*centre.x/max(1.,centre.w);
    cy-=cz*centre.y/max(1.,centre.w);
    float3 u=unit(cx),w=unit(cross(cx,cy)),t=cross(w,u);
    float2 st=waterQuadCorner(id),diag=float2(st.x+st.y,st.x-st.y);
    float3 r=u*st.x+t*st.y;
    o.corners=1.415+float4(diag,-diag);
    o.pos=centre;
    o.pos.xy+=float2(dot(cx,r),dot(cy,r));
    o.uv=st;
    o.ray=float4(dot(cz,u),dot(cz,t),centre.w,abs(dot(cz,w)));
    // Any place in the volume follows from its height: how long ago water that
    // falls freely was at the edge, and at which point of it.
    uint2 e=water.Load2(offset+48u);
    float3 inside=mul(r*extent3,axes);
    float later=inside.y/min(v.y,-.8);
    float2 side=e.y?float2(1,0):float2(0,1);
    o.channel=float4(asfloat(c.xy)+side*dot(inside.xz-v.xz*later,side),max(0,b.w+later),.075+1.24*mixed);
    o.material=float4(1,smoothstep(.000041,.00095,asfloat(e.x)),1,1)*min(2.,fill)*
        smoothstep(.8,3.,centre.w)*smoothstep(1.05,1.9,centre.w/max(.1,length(cz)));
    o.breakup=float4(asfloat(water.Load(offset+56u)),0,mixed,-1.);
    return o;
}
#endif
struct Chord {JetFront depth:SV_Target0;float4 density:SV_Target1;};
#if defined(CROWN_FLIP)
// AI_NAV_WATER_NAPPE. The lumps of a falling sheet. What a parcel looks like
// is settled when it leaves the lip, by two things: where that was and when.
// The place does not move. A gap in a parapet stays where it is, however fast
// the water runs along the parapet; so the streams hang from fixed points and
// only what is in them comes down. (The pattern used to drift with the whole
// horizontal velocity of the water, the part along the lip included: every
// stream of a flooded bridge wandered along the bridge.)
// from: the point of the lip; left: the moment. still: how much of it is the
// lip itself, the rest is the turbulence of the stream that arrives there.
// Returns the value, its slope over `from`, and its change per second.
float4 lipLumps(float2 from,float left,float size,float2 turn,float still){
    float2 g=float2(turn.x*from.x-turn.y*from.y,turn.y*from.x+turn.x*from.y)/size;
    float2 i=floor(g),t=g-i,s=t*t*(3-2*t),d=6*t*(1-t);
    float4 h=random4(int2(i));
    float2 row=lerp(h.xz,h.yw,s.x);
    float4 fixedPart=float4(lerp(row.x,row.y,s.y)-.5,d*float2(lerp(h.y-h.x,h.w-h.z,s.y),row.y-row.x),0);
    // A lump lasts as long as it takes to pass at 3.5 m/s. Turned in time as
    // well, or all of the lip would pulse at once.
    float beat=rcp(size*.28);
    float3 q=float3(g.x+11.7,.8*g.y-.6*left*beat,.6*g.y+.8*left*beat),c=floor(q);
    t=q.xy-c.xy;s=t*t*(3-2*t);d=6*t*(1-t);
    float u=q.z-c.z,e=u*u*(3-2*u),de=6*u*(1-u);
    float4 h0=random4(int2(c.xy)+int(c.z)*int2(37,113)),h1=random4(int2(c.xy)+int(c.z+1)*int2(37,113));
    h=lerp(h0,h1,e);
    row=lerp(h.xz,h.yw,s.x);
    float2 before=lerp(h0.xz,h0.yw,s.x),after=lerp(h1.xz,h1.yw,s.x);
    float3 slope=float3(d*float2(lerp(h.y-h.x,h.w-h.z,s.y),row.y-row.x),de*(lerp(after.x,after.y,s.y)-lerp(before.x,before.y,s.y)));
    float4 moving=float4(lerp(row.x,row.y,s.y)-.5,slope.x,.8*slope.y+.6*slope.z,(.8*slope.z-.6*slope.y)*beat);
    // Between several noises the contrast sinks: restore it.
    float4 sum=(still*fixedPart+(1-still)*moving)*rsqrt(still*still+(1-still)*(1-still));
    return float4(.5+sum.x,float2(turn.x*sum.y+turn.y*sum.z,turn.x*sum.z-turn.y*sum.y)/size,sum.w);
}
#endif
#if defined(CROWN_FLIP)
// AI_NAV_WATER_THREADS. What a fall looks like up close is not a surface but
// how unevenly its water is spread. That goes through four stages on the way
// down: one unbroken stream in long threads; the threads part and swell; they
// break up into comets, dense where they lead and thin behind; single drops.
// It is laid out over the point of the edge and the moment of leaving, so it
// falls with the water, gets longer with its speed, and hangs from the same
// points of the stone. Every volume brings its own along, and only the
// densities add up: a mean between two streams is no place at all.
//
// The stages are the four channels of one picture. Every thread has the same
// place in all of them, so one stage becomes the next: the same thread breaks,
// it is not faded into another picture. A big flow never gets past the first
// two on its way, a trickle is through all four after a few metres. There are
// three such pictures, broad to fine, that take turns along the edge. Made
// once when the game starts, each 6 m of edge by one second, seamless, with
// every coarser level the mean of it.
static const float2 fallTile=float2(6.,1.);
Texture2DArray<float4> fallTable:register(t15);
static const float2 fallCounts[4]={float2(20,6),float2(47,15),float2(116,39),float2(290,104)};
static const float2 fallKinds[3]={float2(1,1),float2(1.55,1.35),float2(.62,.70)};
// How much there is of each size, by stage: what breaks up gets smaller.
static const float4 fallSizes[4]={float4(1.,1.,.60,.22),float4(1.05,1.05,1.,.75),float4(.85,.85,1.,1.15),float4(.60,.60,.80,1.10)};
// Of each stage: shortest tail, how much longer some are, width, how many there
// are, how much of it is unbroken thread, how much comet.
static const float4 fallTail=float4(2.,1.45,.70,.28),fallSpan=float4(.8,1.1,1.7,1.),fallWide=float4(.95,.95,1.05,1.05),
                    fallMany=float4(1.,.97,.85,.50),fallThread=float4(1.25,.85,.25,0),fallComet=float4(.50,.80,1.,1.);
// Mean and deviation that follow from it.
static const float4 fallMean[3]={
    float4(0.807,1.065,0.731,0.247),
    float4(0.725,0.997,0.711,0.244),
    float4(1.13,1.288,0.795,0.244)};
static const float4 fallDeviation[3]={
    float4(0.798,0.648,0.401,0.261),
    float4(0.819,0.667,0.406,0.261),
    float4(0.804,0.661,0.402,0.26)};
float4 FallTablePS(float4 pos:SV_POSITION):SV_Target{
    // Up to 16 by 16 samples of the finest level in one texel of a coarse one.
    uint level=asuint(VP[0][0]),kind=asuint(VP[1][0]),n=1u<<min(level,4u);
    float4 sum=0;
    [loop]for(uint s=0;s<n*n;++s){
        float2 uv=(floor(pos.xy)+(float2(s%n,s/n)+.5)/n)*exp2(level)/1024.;
        int2 salt=int2(613*kind,277*kind);
        // Nothing in it runs in straight columns.
        float2 bent=uv;
        bent.x+=.012*(periodNoise(uv*float2(9,5)+.37*kind,int2(9,5))-.5)+.004*(periodNoise(uv*float2(31,17)+.71*kind,int2(31,17))-.5);
        float4 h=0;
        [loop]for(int o=0;o<4;++o){
            int2 count=max(3,int2(fallCounts[o]*fallKinds[kind]+.5));
            float2 g=bent*count;
            int2 c=int2(floor(g));
            float4 one=0;
            [loop]for(int j=0;j<15;++j){
                int2 at=c+int2(j%3-1,j/3-3),in_=((at%count)+count)%count;
                float4 r=random4(in_+salt+o*int2(97,331)),q=random4(in_*3+salt.yx+o*int2(53,71)+1000);
                float2 d=g-float2(at)-float2(r.x,q.x);
                float4 along=d.y/(fallTail+fallSpan*q.z);
                // The front of a comet is round, its tail runs out to a point.
                float4 wide=fallWide*(.17+.30*r.w)*(d.y<0?1:lerp(1,.45,saturate(along)));
                float4 body=d.y<0?exp(-d.y*d.y*42.):exp(-float4(1.1,1.1,2.4,2.4)*along)*smoothstep(1.25,.7,along);
                one+=body*exp(-d.x*d.x/(wide*wide))*(.35+.65*q.w)*(r.yyyy<fallMany);
            }
            float thread=periodNoise(float2(g.x+.5,bent.y*3+.31*o),int2(count.x,3))-.5;
            h+=fallSizes[o]*(fallComet*one+1.6*fallThread*thread);
        }
        sum+=(h-fallMean[kind])/fallDeviation[kind];
    }
    return saturate(.5+sum*rcp(n*n)*(1./7.));
}
// 0 on the mean and 1 for one standard deviation, all four stages.
float4 fallPicture(float2 uv,uint kind,float level){
    return 7.*(fallTable.SampleLevel(waterRepeat,float3(uv,kind),level)-.5);
}
float fallStage(float4 h,float stage){
    uint s=min(uint(stage),2u);
    float w=stage-s;
    return lerp(h[s],h[s+1u],w)*rsqrt(1-.8*w*(1-w));
}
// far: metres fallen, in lengths that this flow holds together. Returns how
// dense it is here, and the stage.
float2 fallGrainAt(float2 edge,float left,float far,float level){
    float2 place=float2(dot(edge,float2(.83,.56)),left);
    // Not all along the edge at once.
    far*=.65+.8*waterNoise(place*float2(.37,.9)+7.7);
    float stage=far<.35?far*(1./.35):far<.95?1+(far-.35)*(1./.6):2+saturate((far-.95)*(1./1.5));
    // Which of the three: changes every metre or two.
    float turn=7*waterNoise(place*float2(.31,.6)+3.1)+5*waterNoise(place*float2(.83,.25)+17.7);
    uint k=uint(turn);
    float w=smoothstep(.2,.8,frac(turn));
    float one=fallStage(fallPicture(place/fallTile,k%3u,level),stage),two=fallStage(fallPicture(place/fallTile+.37,(k+1u)%3u,level),stage);
    return float2(lerp(one,two,w)*rsqrt(w*w+(1-w)*(1-w)),stage);
}
float2 fallGrain(float2 edge,float left,float flown,float far,float px){
    float swift=sqrt(9.+96.*flown*flown);
    float2 texels=px*float2(1.,1./swift)/fallTile*1024.;
    return fallGrainAt(edge,left,far,.5*log2(max(1.,texels.x*texels.y)));
}
float fallContrast(float stage){return .55+.22*stage;}
// Single drops, the finest grain that the picture can show. They come down by
// themselves and are renewed eight times a second, before any shear between two
// streams could draw them out into hair.
float looseDrops(float3 p,float speed,float px){
    float grain=log2(max(1.,2.1*px/.045)),step4=floor(grain),drops=0;
    float2 where=float2(dot(p,float3(.80,0,.60)),p.y);
    [unroll]for(int m4=0;m4<2;++m4){
        float turn4=clock*8+.5*m4,cycle=floor(turn4),part4=turn4-cycle;
        float2 c4=where+float2(0,speed*(part4-.5)*.125)+11.3*frac(cycle*.618+.31*m4);
        [unroll]for(int j4=0;j4<2;++j4){
            float size=.045*exp2(step4+j4);
            drops+=(1-abs(2*part4-1))*(j4?grain-step4:1-(grain-step4))*smoothstep(.60,.80,waterNoise(c4/float2(size,2.2*size)+float2(7.9,23.1)*(step4+j4)));
        }
    }
    return drops;
}
#endif
Chord FallPS(FallVertex q){
    float r=1-dot(q.uv,q.uv);
    clip(r-.001);
    float dz=q.ray.w*sqrt(max(0.,r));
    float mid=dot(float3(q.uv,1),q.ray.xyz);
    float front=max(.1,mid-dz);
    float back=min(mid+dz,depthAt(q.pos.xy*jetScale*screen.xy));
    float chord=back-front;
    clip(chord-.001);
    Chord o;
    // Reject an invisible kernel before it can bias the surface depth.
    // The near plane may intersect the kernel of a foreground droplet.
    // Such a kernel cannot set the surface of a distant, unrelated jet.
    // Integral of (1-r^2) through this clipped chord, normalized by
    // 5/2 so that the volume integral is unchanged. The derivative is
    // continuous where neighbouring supports enter and leave a pixel.
    float lo=(front-mid)/max(.00001,q.ray.w);
    float hi=(back-mid)/max(.00001,q.ray.w);
    float kernel=2.5*max(0,r-(lo*lo+lo*hi+hi*hi)*(1./3.));
    float optical=chord*kernel*smoothstep(.22,1.8,front);
    clip(q.material.x*optical-.00007);
    o.density=q.material*optical;
    // The transport domain is independent of which packet happens
    // to be nearest. Adjacent substeps agree on the discharge time.
    float2 stream=float2(dot(q.channel.xy,float2(.91,.77)),q.channel.z-clock);
#if defined(CROWN_FLIP)
    float4 pattern=.5;
    bool nappe=q.breakup.w<0.&&q.breakup.w> -1.5;
    // The face and the gaps of a nappe are made in the resolve.
    [branch]if(!nappe)pattern=waterDetail.SampleLevel(waterRepeat,stream*float2(1./32.,1./16.),0);
    else{
        pattern.b=4+min(6.,q.channel.z);           // how long it has been in the air
        float2 grain=fallGrain(q.channel.xy,clock-q.channel.z,q.channel.z,4.905*q.channel.z*q.channel.z*q.breakup.x,
            2*front*screen.y*jetScale/length(VP[1].xyz));
        // A body of water is one piece with streaks on it (nappeBody).
        float body=nappeBody(rcp(max(.02,q.breakup.x)));
        grain.y*=lerp(1.,.62,body);
        float uneven=grain.x,sigma=fallContrast(grain.y)*(1-.72*body);
        // Towards its rim a volume is only its densest clumps: where no other
        // one follows, the sheet ends in rags and not along a line.
        o.density*=exp(sigma*uneven-.5*sigma*sigma)*lerp(1,1.35*smoothstep(-.7,.7,uneven+3.4*(r-.42)),saturate(grain.y)*(1-body));
        q.channel.xy=grain;q.channel.w=.075+1.24*body;
    }
    [branch]if(!nappe&&q.breakup.w<0.){
#else
    float4 pattern=waterDetail.SampleLevel(waterRepeat,stream*float2(1./32.,1./16.),0);
    [branch]if(q.breakup.w<0.){
#endif
        float mixed=q.breakup.z;
        // Erode the margins first, in a world-space cross section.
        float side=dot(q.channel.xy,float2(-.43,1.24));
        float2 advected=float2(1.81*stream.x+.72*side,stream.y*7.3+.26*side)+pattern.b*.64;
        float cloud=waterDetail.SampleLevel(waterRepeat,advected*(1./32.),0).g;
        float shear=saturate(mixed*(1.67-.83*r));
        float strands=smoothstep(.25,.79,.63*pattern.b+.37*cloud);
        [branch]if(q.breakup.w< -1.5){
            // Surface waves amplify downstream. Keep a clear refracting
            // centre and split the mixed outer annulus into narrow threads.
            // Filter features below the half-resolution pixel footprint.
            float resolved=smoothstep(.65,3.5,q.breakup.x/max(.0001,front*screen.y*jetScale));
            float layer=saturate(mixed*(1.85-1.05*r));
            float strip=.34*pattern.b+.66*cloud;
            float crest=smoothstep(.32,.72,strip);
            float weight=lerp(1.,.025+2.12*crest,layer*resolved);
            o.density*=weight;
            o.density.w*=lerp(.85,1.36,layer*crest);
            pattern.b=lerp(.5,strip,resolved);
        }else o.density*=lerp(1.,.045+1.90*strands,shear);
    }else [branch]if(q.breakup.w>=0.&&q.breakup.z>.01){
        float scatter=q.breakup.z;
        float2 st=q.local;
        float2 phase=q.breakup.xy+float2(st.x*2.7,st.y*1.27);
        float cloud=1.6*waterDetail.SampleLevel(waterRepeat,phase*(1./32.),0).g;
        float envelope=r*r*smoothstep(2.5,12.,front);
        float target=lerp(.103,.018,scatter)*lerp(1.,1.21,saturate(q.breakup.w));
        [branch]if(q.breakup.w>1.5){
            // A returning parcel projects many thin filaments. Filter
            // the transverse pattern at the half-resolution pixel size.
            // Positions remain attached to the moving parcel, not screen UV.
            float swift=q.breakup.w-2.;
            float pitchPx=clamp(front*screen.y*(2.4*jetScale),.117,.55);
            float2 at=st/float2(pitchPx,.21+.59*swift)+q.breakup.xy;
            float2 uv0=floor(at);
            float seed=waterDetail.SampleLevel(waterRepeat,(uv0+.5)*(1./1024.),0).r;
            float2 local=frac(at)-float2(.24+.52*seed,.31+.38*frac(seed*13.7));
            float core=saturate(1.-abs(local.x)*3.95)*saturate(1.-local.y*local.y*6.45);
            float thread=core*core*(.73+1.8*seed);
            cloud=lerp(cloud,.68*cloud+.045+3.55*thread,scatter);
            target=lerp(.21,.036,scatter);
            envelope=lerp(envelope,r*(.63+.37*r),.56);
        }
        float w=target*(1-exp(-o.density.x/max(.0001,target)))*cloud*envelope;
        o.density*=lerp(1.,w/max(.00001,o.density.x),smoothstep(.01,q.breakup.w>1.5?.54:.24,scatter));
    }
    // Weight front positions by projected fluid and inverse distance.
    // A grazing kernel cannot take over the normal of a whole stream.
    // The 16th power costs four multiplies. Bound both ends so the
    // moments stay in range over the entire valley.
    float k=max(.024,24./(front+1.));
    k*=k; k*=k; k*=k; k*=k;
#if defined(CROWN_FLIP)
    o.depth=float4(front,1,q.channel.xy)*(k*o.density.x);
#else
    o.depth=float2(front,1)*(k*o.density.x);
#endif
    o.density.zw*=float2(pattern.b,q.channel.w);
    return o;
}
float4 ResolveFallVS(uint id:SV_VertexID):SV_POSITION{
    return float4(id==1?3:-1,id==2?3:-1,0,1);
}
float jetZ(int2 index){
    float2 z=jetDepth.Load(int3(index,0)).xy;
    return z.y>1.e-33?z.x/max(1.e-33,z.y):8192.;
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_VEIL. How much gets through the falling water in front of
// `z`. A sheet that wrote its depth hid all the spray behind it, and it did so
// where it was a haze of one per cent: the spray broke off along the rim of
// something that nobody could see. The sheets write no depth any more; what
// is drawn after them asks here instead.
float jetVeil(float2 pixel,float z){
    int2 at=int2(pixel*(1./jetScale));
    float near=jetZ(at);
    [branch]if(near>=z)return 1;
    float4 data=jetDensity.Load(int3(at,0));
    float air=smoothstep(.075,1.19,data.w/max(.003,data.x));
    return lerp(1,exp(-data.x*(.78+4.2*air)),smoothstep(0,.5,z-near));
}
#endif
float rangeSample(int2 texel,int2 last,float refZ,float invRange){
    float dz=jetZ(clamp(texel,int2(0,0),last))-refZ;
    float w=saturate(1-abs(dz)*invRange);
    return dz*w*w;
}
struct JetPixel {float4 color:SV_Target;float z:SV_Depth;};
JetPixel ResolveFallPS(float4 pos:SV_POSITION){
    int2 index=int2(pos.xy*(1./jetScale));
    float mid=jetZ(index);
    clip(8000.-mid);
    float2 uv=pos.xy*screen.xy;
    float4 data=jetDensity.SampleLevel(waterLinear,uv,0);
    clip(data.x-.002);
    float3 mean=data.yzw/max(.003,data.x);
    float mud=saturate(mean.x),air=smoothstep(.075,1.19,mean.z);
    float foamFan=smoothstep(1.5,2.12,mean.z);
    // Fit a local tangent to the same layer at a world-space scale.
    // A fixed 2 texel stencil resolves the cross sections of the kernels
    // when the discharge fills the view. Bound the radius and reject
    // discontinuities so this stays one pass on the half-res buffers.
    int2 last=int2(ceil((1./jetScale)/screen.xy))-1;
    float thick=saturate(.27*data.x);
    const float scale=rcp(clamp(.66+.012*mid+1.5*thick,.75,3.4));
    float stepPx=clamp((.20+.54*thick)*length(VP[1].xyz)/max(.0001,(2.*jetScale)*mid*screen.y),1.,22.);
    int h=(int)(stepPx+.5),d=max(1,(int)(stepPx*.7+.5));
    float west=rangeSample(index-int2(h,0),last,mid,scale);
    float east=rangeSample(index+int2(h,0),last,mid,scale);
    float north=rangeSample(index-int2(0,h),last,mid,scale);
    float south=rangeSample(index+int2(0,h),last,mid,scale);
    float nw=rangeSample(index+int2(-d,-d),last,mid,scale);
    float ne=rangeSample(index+int2(d,-d),last,mid,scale);
    float sw=rangeSample(index+int2(-d,d),last,mid,scale);
    float se=rangeSample(index+int2(d,d),last,mid,scale);
    float front=mid+.11*(north+south+east+west+nw+ne+sw+se);
    float2 slope=float2((east-west)*h+(ne+se-nw-sw)*d,(north-south)*h+(nw+ne-sw-se)*d);
    slope*=rcp(h*h+2*d*d);
    float2 ndc=float2(2*uv.x-1,1-2*uv.y);
    float3 dx=VP[0].xyz/dot(VP[0].xyz,VP[0].xyz);
    float3 dy=VP[1].xyz/dot(VP[1].xyz,VP[1].xyz);
    float3 ray=VP[3].xyz+ndc.x*dx+ndc.y*dy;
    float3 view=-unit(ray);
    float3 slopeX=dx*((4*jetScale)*screen.x*front)+ray*slope.x;
    float3 slopeY=dy*((4*jetScale)*screen.y*front)+ray*slope.y;
    float3 n=unit(cross(slopeY,slopeX));
    n=dot(n,view)<0?-n:n;
    float t=mean.z-clock;
#if defined(CROWN_FLIP)
    float flown=clamp(mean.y-4,0.,6.),sheet=saturate((mean.y-1)*(1./3.));
    if(mean.y>1)mean.y=.5;
#endif
    float thread=saturate(.5+2.16*(mean.y-.5));
    // Fine detail has a much shorter correlation length. Project in
    // world space only at this scale so that source contours stay stable.
    float3 p=eye.xyz+ray*front;
    // Three non-parallel projections break up ribbons along an
    // oblique sheet. The transported discharge time drives every
    // octave. Remove sub-pixel detail before the colour threshold.
    float dist=mid*screen.y;
    float2 q=float2(dot(p,float3(.83,.27,.65)),dot(p,float3(-.57,.21,.87)));
    float warp=noise2(float2(5.83*t,.86*q.y)+1.18*thread);
    float2 flowCoord=float2(1.74*q.x+1.06*warp,10.2*t+.49*q.y);
    float wake=noise2(flowCoord+float2(.83*thread,.64*warp));
    float ripple=noise2(float2(21.9*t,3.46*q.y)+1.43*wake);
    float fine=noise2(float2(q.y+q.x,q.x-q.y)*4.3+float2(30.1*t,9.61*t)+ripple);
    fine=lerp(fine,.5,smoothstep(.043,.143,dist));
    ripple=lerp(ripple,.5,smoothstep(.095,.25,dist));
    float lines=smoothstep(.39,.79,.13*warp+.40*thread+.20*wake+.17*ripple+.10*fine);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_NAPPE. The front water knows where it left the lip. That
    // is all it takes to draw its lumps in full resolution. The turbulence that
    // spreads the sheet (JetEnvelope) heaves its face by as much: a hand at
    // the lip, more than a metre where both mixing layers have met.
    float4 at=0;
    float2 grid=pos.xy*(1./jetScale)-.5;
    int2 corner=int2(floor(grid));
    float2 part=grid-corner;
    [unroll]for(int m=0;m<4;++m){
        int2 o4=int2(m&1,m>>1);
        float4 one=jetDepth.Load(int3(clamp(corner+o4,int2(0,0),last),0));
        if(one.y<=1.e-33)continue;
        one/=one.y;
        float w=(o4.x?part.x:1-part.x)*(o4.y?part.y:1-part.y);
        if(abs(one.x-mid)<rcp(scale))at+=w*one;
    }
    at/=max(1.e-4,at.y);
    front+=clamp(at.x-mid,-2.,2.); // between the texels, not in blocks
    float mixed=saturate((mean.z-.075)/1.24)*(1-foamFan),bulk=mixed*sheet;
    float torn=smoothstep(.02,.55,mixed),px=2*front*screen.y/length(VP[1].xyz);
    float left=clock-flown;
    float swell=(.07+.83*mixed)*saturate(.6*data.x),heave=0,rise=.5,mid2=.5,small=.5,big=.5,uneven=0,drops=0,dense=data.x,stage=0;
    [branch]if(sheet<.5){
        float4 lump0=lipLumps(at.zw,left,3.4,float2(.83,.56),.72);
        float4 lump1=lipLumps(at.zw+31.7,left,1.35,float2(.36,.93),.62);
        float4 lump2=lerp(lipLumps(at.zw+77.1,left,.47,float2(.95,-.31),.35),float4(.5,0,0,0),smoothstep(.05,.16,px));
        big=lump0.x;mid2=lump1.x;small=lump2.x;
        // A steep face shows less ground plan per metre: finer lumps take over.
        float steep=smoothstep(.75,.30,abs(n.y));
        float lump=lerp(.52,.30,steep)*big+lerp(.33,.42,steep)*mid2+lerp(.15,.28,steep)*small;
        rise=smoothstep(.24,.76,lump);
        // The height of a lump goes with its size, the small ones a little flatter.
        heave=swell*(2.9*(big-.5)+.80*(mid2-.5)+.14*(small-.5));
        float2 lean=swell*(2.9*lump0.yz+.80*lump1.yz+.14*lump2.yz);
        // Where both mixing layers meet the core is gone: gaps open.
        data.x*=lerp(1.,.08+1.8*smoothstep(.28,.72,lump),smoothstep(.12,.62,mixed));
        // Down the stream the place stays and the moment changes, by one second
        // for every metre per second that the water has.
        float3 bump=float3(lean.x,0,lean.y),down=float3(0,-1,0)+n*n.y;
        down*=rcp(max(.2,length(down)));
        float later=swell*(2.9*lump0.w+.80*lump1.w+.14*lump2.w);
        bump-=down*(dot(down,bump)+later*rcp(max(2.,9.81*flown)));
        bump-=n*dot(n,bump);
        n=unit(n-bump*min(1.,1.5*rsqrt(max(1.e-6,dot(bump,bump)))));
        n=dot(n,view)<0?unit(n-2*dot(n,view)*view):n;
    }else{
        // The volumes brought their pattern along (fallGrain). How dense it is
        // here against its surroundings says what stands out.
        uneven=clamp(at.z,-3.,3.);
        stage=clamp(at.w,0.,3.);
        torn=saturate(stage*.5);mixed=torn;air=torn;swell=(.07+.83*mixed)*saturate(.6*data.x);
        rise=smoothstep(-1.5,1.5,uneven);
        heave=.35*swell*uneven;
        drops=looseDrops(p,9.81*flown,px)*saturate(stage-.8);
        // Every thread is a rib of the face.
        float rib=lerp(lerp(.050,.025,torn),.085,bulk)*uneven;
        float2 ribs=clamp(float2(ddx(rib),-ddy(rib))*rcp(px),-.8,.8)*(1-.6*torn*(1-bulk));
        n=unit(n-unit(dx)*ribs.x-unit(dy)*ribs.y);
        dense=data.x*(1+.7*(drops-.18)*torn);
    }
#endif
    n=unit(n+float3(.27*(wake-.5)+.18*(thread-.5),.17*(fine-.5),.23*(ripple-.5)+.1*(warp-.5)));
    float facing=abs(dot(n,unit(sun.xyz)));
    float3 waterLight=float3(.36,.46,.54)+sunColor*(.05+.13*facing);
    float3 tint=lerp(float3(.018,.176,.225),float3(.305,.155,.058),mud);
    float3 froth=lerp(float3(.63,.81,.83),float3(.62,.51,.35),mud);
    float frothMix=saturate(.019+.082*air+(.068+.316*air)*lines+.23*air*lines*smoothstep(.57,.83,fine));
    frothMix=lerp(frothMix,saturate(.19+.36*lines+.18*wake+.20*(fine-.4)),foamFan);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_NAPPE. Torn water is a rough white body: the lumps catch
    // the sun, the gaps between them lie in the shade of the lumps.
    float crest=rise;
    float froth2=.42*mid2+.34*small+.24*big; // white in threads, not on every lump
    frothMix=lerp(frothMix,saturate(lerp(.03,.26,torn)+.66*smoothstep(lerp(.68,.36,torn),lerp(.90,.68,torn),froth2)+.10*(fine-.5)),.9*torn);
    float sunlit=saturate(.42+.58*dot(n,unit(sun.xyz)));
    float3 lit=float3(.33,.41,.48)*(.7+.3*saturate(n.y))+sunColor*(.02+.20*sunlit);
    waterLight=lerp(waterLight,lit*lerp(.70,1.10,crest),max(.35,torn));
#endif
#if defined(CROWN_FLIP)
    // Drops of a millimetre: a litre of them has six square metres of skin, a
    // litre of clear water has next to none. So the same water is glass at the
    // edge and white below. The light goes around in it and comes out white.
    // In the threads it lies bare to the sky, between them in their shade.
    float bright=smoothstep(-1.6,2.0,uneven+1.5*(rise-.5)),white4=sheet*saturate(1.15*torn+.25*smoothstep(.6,1.6,uneven));
    frothMix=lerp(frothMix,1,white4);
    froth=lerp(froth,lerp(float3(.90,.96,.99),float3(.80,.72,.60),mud),sheet);
    float3 around=float3(.32,.41,.50)*lerp(.62,1.,bright)+sunColor*(.03+.20*bright*saturate(.40+.60*dot(n,unit(sun.xyz))));
    waterLight=lerp(waterLight,around,white4);
#endif
    float3 color=lerp(tint,froth,frothMix)*waterLight;
    float3 sky=skyProbe.SampleLevel(waterLinear,reflect(-view,n),1.36+air*2.2).rgb;
    float g=1-saturate(abs(dot(n,view))),g2=g*g;
#if defined(CROWN_FLIP)
    // A heaving face never shows the whole sky at a grazing angle.
    color=lerp(color,sky,(.071+lerp(.26,.10,torn)*g2*g2*g)*(1-.64*air)*(1-.85*white4)); // drops do not mirror
    color*=1+.30*(drops-.18)*white4;
#else
    color=lerp(color,sky,(.071+.51*g2*g2*g)*(1-.64*air));
#endif
    // Aerated, thin streams have many more scattering interfaces per
    // metre than a clear pool. The depth integral still goes to zero at
    // the silhouette. Refract only the uncovered part of the scene.
    float tau=data.x*(.78+.32*mud+air*(3.34+2.56*lines))*(.83+.34*thread);
#if defined(CROWN_FLIP)
    tau=lerp(tau,dense*lerp(2.5,17.,torn)*(1+.6*mud)+1.3*drops*torn*smoothstep(.002,.03,data.x),sheet);
#endif
    // Two regimes. A water core has a refractive interface. An optically
    // thin spray mainly scatters light, without a solid ellipsoid normal.
    float fragmented=foamFan*(1.-smoothstep(.08,.41,data.x));
    tau*=1.+foamFan*(.42+.77*fine);
    color=lerp(color,lerp(froth*waterLight,sky,.16),.64*fragmented);
    float absorb=1-exp(-tau);
    float distortion=(1-absorb)*saturate(4.6*data.x)*(.59-.37*air);
    distortion*=1.-.97*fragmented;
    float2 offset=float2(dot(n,unit(dx)),-dot(n,unit(dy)))+float2(thread-.5,fine-.5);
    float2 bent=uv+offset*min(.022,(.28*data.x+.064)/max(.5,front));
    distortion*=edgeConfidence(bent)*smoothstep(.1,1.8,depthAt(bent)-front);
    float3 behind=opaqueImage.SampleLevel(waterLinear,bent,0).rgb;
    float alpha=absorb+distortion;
    // A clear interface still reflects the environment when the optical
    // path is short. Coverage fades with thickness at subpixel margins.
    float interfaceWeight=(.0204+.9796*g2*g2*g)*saturate(15.*data.x)*(1.-air);
    float3 body=absorb*color+distortion*behind;
    alpha=lerp(alpha,1.,interfaceWeight);
    color=lerp(body,sky,interfaceWeight)/max(.001,alpha);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_THREADS. A sheet in two layers. Below, the water itself:
    // one looks through it, bent by its ribs, and it takes the red out of what
    // is behind and glows in its own colour the thicker it is. Above, the white
    // of the clumps that are full of air, and only that. When the flow falls
    // off fewer clumps are dense enough to be white, and the rest gets thin and
    // clear; it does not turn white because it has come apart.
    [branch]if(sheet>.5){
        // Both layers are one pattern. Where it is dense the water is thick and
        // deep in colour, and the very hearts of that are white. (The body used
        // to be drawn smooth and only the white in clumps: a stream that goes
        // on and spurts at the same time, and before it broke up, jelly.)
        float sigma=fallContrast(stage)*(1-.72*bulk);
        float even=data.x*exp(-clamp(sigma*uneven-.5*sigma*sigma,-1.6,1.6)); // the same without its pattern
        float deep=lerp(even,dense,.8);
        float heart=smoothstep(1.05-.24*stage,3.2-.36*stage,uneven+.7*drops);
        float white=min(.80,.42+.16*stage)*(.92*heart*(1-exp(-18.*dense))+.48*(1-heart)*(1-exp(-(3.+2.*stage+4.*drops)*dense)));
        float film=1-exp(-26.*deep);
        float2 through=uv+(float2(dot(n,unit(dx)),-dot(n,unit(dy)))*.8+.35*uneven*float2(.4,.9))*min(.012,(.10*even+.035)/max(.5,front));
        if(depthAt(through)<front)through=uv;
        float3 clearing=exp(-(lerp(float3(7.5,1.9,1.45),float3(2.2,3.9,7.0),mud)*(1.5*deep+.03)));
        float3 glow=lerp(float3(.045,.27,.34),float3(.40,.26,.14),mud)*(float3(.34,.43,.51)*lerp(.75,1.05,bright)+sunColor*(.05+.12*facing));
        float3 clear=opaqueImage.SampleLevel(waterLinear,through,0).rgb*clearing+glow*(1-exp(-(4.6+3*mud)*(deep+.02)))*(1+.22*clamp(uneven,-2.,2.));
        clear=lerp(clear,sky,(.03+.42*g2*g2*g)*(1-.6*torn));
        clear+=sunColor*.55*pow(saturate(dot(reflect(-view,n),unit(sun.xyz))),70.)*(1-.8*torn);
        float3 foam=froth*around*(1+.30*(drops-.18));
        [branch]if(bulk>.01){
            // The lake bends over the edge: the same colour, mirror and sun as
            // on its surface (WaterPS). It is churned through, so light goes
            // several times as far in it as it is thick. Then white on top,
            // in streaks that widen on the way down.
            float thick4=.35+5.*even;
            float3 pass4=exp(-lerp(float3(.31,.092,.058),float3(.72,1.07,1.54),mud)*thick4*1.6);
            float3 lake=lerp(float3(.018,.182,.218),float3(.34,.167,.058),mud)*(float3(.39,.50,.65)+.28*sunColor*facing);
            float3 solid=opaqueImage.SampleLevel(waterLinear,through,0).rgb*pass4+lake*(1-pass4);
            float fresnel4=(.02+.98*g2*g2*g*.55);
            solid=lerp(solid,skyProbe.SampleLevel(waterLinear,reflect(-view,n),1.4).rgb,min(.7,fresnel4+.03));
            solid*=1+.16*clamp(uneven,-2.,2.);
            float3 h4=unit(unit(sun.xyz)+view);
            solid+=sunColor*.30*pow(saturate(dot(n,h4)),90.);
            float down4=saturate(stage*(1./1.9));
            float streak=smoothstep(lerp(1.7,-.55,down4),lerp(2.9,1.5,down4),uneven+.8*drops);
            clear=lerp(clear,solid,bulk);
            white=lerp(white,.94*streak,bulk);
            film=lerp(film,1-exp(-40.*even),bulk);
        }
        alpha=1-(1-film)*(1-white);
        color=(clear*film*(1-white)+foam*white)/max(.001,alpha);
        // Near the lens and at the rim of the picture as before.
        alpha*=smoothstep(.002,.012,data.x);
    }
#endif
    if(waterFields&dyeDebug){
        color=lerp(float3(.042,.157,.37),float3(1.3,.45,.015),saturate(3*sqrt(mud)));
        alpha=1-exp(-2.3*data.x);
    }
    clip(alpha-.009);
    JetPixel o;
    o.color=float4(color*alpha,alpha);
#if defined(CROWN_FLIP)
    front-=heave;
#endif
    o.z=saturate(screen.z+screen.w/max(.1,front));
    return o;
}
// A display-only sphere sits on an actual moving packet. Its colour
// depends on the fixed edge/birth pair, never on a compaction slot.
struct ProbeVertex {
    float4 clip:SV_POSITION;
    float2 uv:TEXCOORD0;
    nointerpolation float3 color:TEXCOORD1;
};
ProbeVertex ProbeVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    ProbeVertex o=(ProbeVertex)0;
    uint offset=fallBase(extent.x*extent.y,waterFields&1u)+fallHeaderBytes+instance*fallBytes;
    float label=asfloat(water.Load(offset+52));
    uint key=randomBits(water.Load(offset+44)^randomBits(water.Load(offset+60)));
    float3 p=asfloat(water.Load3(offset));
    float4 centre=mul(VP,float4(p,1));
    if(centre.w<.25||label<.001||(key&7u)){o.clip=float4(0,0,0,1);return o;}
    float2 st=waterQuadCorner(id);
    float2 uv=float2(-st.y,st.x); // retain the probe's opposite diagonal
    o.clip=centre;
    o.clip.xy+=uv*screen.xy*centre.w*(9+7*saturate(label*3.));
    o.uv=uv;
    o.color=lerp(float3(1.35,.34,.033),float3(2.6,1.9,.22),randomDrop(key+1u));
    return o;
}
float4 ProbePS(ProbeVertex o):SV_Target{
    float d=dot(o.uv,o.uv);
    clip(1-d);
    float3 n=float3(o.uv,sqrt(saturate(1-d)));
    float rim=1-smoothstep(.55,.7,d);
    float value=.65+.78*saturate(dot(n,float3(-.44,.55,.71)));
    return float4(lerp(float3(.007,.012,.034),o.color*value,rim),1);
}

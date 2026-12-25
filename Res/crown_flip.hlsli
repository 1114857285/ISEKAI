// AI_NAV_WATER_FLIP. The particle water near the camera as one surface:
// front depth of small spheres, a narrow-range filter (after Truong &
// Yuksel 2018), then the same shading as the flood sheet around it.
// Disparity (1/z) is filtered in symmetric pairs. It is linear on any
// plane, so a level pool stays exactly level at a grazing view.
// The two pictures and rayAt are in crown_flood.hlsli: the sheet reads them.
struct Bead {
    float4 clip:SV_POSITION;
    nointerpolation float4 ball:TEXCOORD0;   // centre, radius
    nointerpolation float4 load:TEXCOORD1;   // velocity xz, foam, thickness scale
    nointerpolation float2 phase:TEXCOORD2;  // of its foam
};
// Inside the liquid a parcel is one bead of the surface. Away from it, it
// comes apart and is no surface any more: crown_torn.hlsli draws it.
Bead FlipVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    Bead o=(Bead)0;
    o.clip=float4(0,0,0,1);
    uint n=extent.x*extent.y;
    uint a=flipParticle(n,water.Load(flipBase(n)+FLIP_PING),instance);
    uint4 raw=water.Load4(a);
    [branch]if(!(raw.w>>31u))return o;     // buried in the liquid
    float cell=asfloat(water.Load(flipBase(n)+FLIP_WINDOW+16u));
    float4 v=asfloat(water.Load4(a+16u));
    float open=smoothstep(.08,.62,float((raw.w>>16u)&255u)/255.),edge=smoothstep(.30,.0,open);
    if(open>.30)return o;
    // What has just come down is taken in without a bump on the water.
    uint torn=(raw.w>>25u)&63u;
    if(torn>5u)return o;
    float3 p=asfloat(raw.xyz);
    float r=.66*cell*(.93+.14*float(raw.w&255u)/255.)*lerp(.72,1,edge);
    float solid=cell*cell*cell/8./(4.18879*r*r*r);
    p.y-=(r-.25*cell)*(1-open);            // the top of the beads is the level
    // AI_NAV_WATER_BASE lifts the parcels too. Only beside a body the long
    // waves are their own motion already: they are pushed by it as well.
    {
        uint i=indexOf(uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent)-1)));
        float calm=(1-open)*smoothstep(1.2,.4,waterOver(p,i));
        [branch]if(calm>0){
            float own=swellBeside(p.xz);
            p.y+=calm*waveLimit(swellAt(p.xz,cell).x-own*swellAt(p.xz,4*cell).x,waterDepth(i)).x;
        }
    }
    o.phase=float2(randomDrop(raw.w&65535u),1+randomDrop((raw.w&65535u)+7u));
    // Near the rim the sheet is drawn, and its level: a parcel that comes
    // apart there draws a dotted line along the window. One that has really
    // left the water stays.
    [branch]if(open>0&&!(raw.w&flipAloft)){
        uint i=indexOf(uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent)-1)));
        float free=particleShare(p.xz)*particleSeam(p.xz,false);
        if(waterOver(p,i)-swellAt(p.xz,cell).x<lerp(.6,.25,free)&&free<.93)return o;
    }
    float4 c=mul(VP,float4(p,1));
    [branch]if(c.w<r+.25)return o;
    // Bound the perspective outline of the sphere.
    float grow=r*1.06*c.w/sqrt(max(.01,c.w*c.w-r*r));
    float2 st=waterQuadCorner(id);
    o.clip=c;
    o.clip.xy+=st*grow*float2(length(VP[0].xyz),length(VP[1].xyz))*(1+.35*abs(c.xy)/c.w);
    o.ball=float4(p,r);
    // A lump that is hurled through the air takes some of it along.
    v.w=max(v.w,.7*smoothstep(5.,11.,length(v.xyz))*saturate(8*open));
    o.load=float4(v.xz,v.w*(.45+1.1*float((raw.w>>8u)&255u)/255.),solid);
    return o;
}
struct BeadPixel {float front:SV_Target0;float4 motion:SV_Target1;};
// (front, chord) in view-axis metres; chord 0 on a miss.
float2 hitBall(float3 ray,float3 ball,float r){
    float a=dot(ray,ray),b=dot(ray,ball),disc=b*b-a*(dot(ball,ball)-r*r);
    if(disc<=0)return float2(flipNone,0);
    float root=sqrt(disc);
    return float2((b-root)/a,2*root/a);
}
BeadPixel FlipPS(Bead q){
    float2 uv=q.clip.xy*screen.xy*2.;
    float3 ray=rayAt(float2(2*uv.x-1,1-2*uv.y)),ball=q.ball.xyz-eye.xyz;
    float2 hit=hitBall(ray,ball,q.ball.w);
    float foam=q.load.z;
    {
        // The foam has holes and threads of a hand's breadth. They belong to
        // the parcel, so that the pattern goes where the water goes.
        float3 l=(ray*hit.x-ball)/q.ball.w,turn=float3(q.load.w*917.,q.phase.y*311.,q.phase.x*173.);
        float a=sin(dot(l,float3(4.1,2.3,3.2))+turn.y)+sin(dot(l,float3(-2.7,4.4,1.9))+turn.z);
        float b=sin(dot(l,float3(5.3,-6.1,4.7))+turn.z*1.7)+sin(dot(l,float3(3.9,5.2,-6.6))+turn.y*2.3);
        foam*=saturate(.62+.38*a+.3*b)*1.45;
    }
    // The surface goes on behind a solid that stands in it: the sheet has to
    // know, or it would be drawn across a ball that pushes the water down.
    // The resolve is depth tested and leaves the solid in front.
    clip(min(hit.y-1.e-5,depthAt(uv)+3-hit.x));
    BeadPixel o;
    o.front=hit.x;
    o.motion=float4(q.load.xy,foam,1)*(hit.y*length(ray)*q.load.w);
    return o;
}
// AI_NAV_WATER_TILES. Where there are particles at all: one texel for 16 x 16 of
// the splatted picture, and the passes over it draw only those tiles and what
// the filter can reach from them (19 texels, so two tiles). Laid over the whole
// screen they took 0.8 ms of a view without a drop in the air.
Texture2D<float> flipTiles:register(t20);
static const int flipTile=16;
float FlipTilesPS(float4 pos:SV_POSITION):SV_Target{
    float2 size=ceil(.5/screen.xy);
    int2 at=int2(pos.xy)*flipTile;
    float4 near=flipNone;
    [loop]for(uint k=0;k<64u;++k)
        near=min(near,flipDepth.GatherRed(waterLinear,(at+int2(2u*(k&7u),2u*(k>>3u))+1)/size));
    return any(near<flipNone)?1:0;
}
float4 FlipTileVS(uint id:SV_VertexID,uint instance:SV_InstanceID):SV_POSITION{
    uint w,h;
    flipTiles.GetDimensions(w,h);
    int2 t=int2(instance%w,instance/w);
    float any=0;
    [loop]for(uint k=0;k<25u;++k)any=max(any,flipTiles.Load(int3(t+int2(k%5u,k/5u)-2,0)));
    if(any<=0)return float4(0,0,0,1);
    float2 uv=(t+float2(id&1u,id>>1u))*(2*flipTile)*screen.xy;
    return float4(2*uv.x-1,1-2*uv.y,0,1);
}
float smoothDepth(int2 at,int2 along,bool vertical){
    float z=flipDepth.Load(int3(at,0));
    [branch]if(z>=flipNone){
        // A gap of a few pixels in the body of the water is closed: on both
        // sides there must be bulk of one layer. Drops are never joined.
        float side[2]={flipNone,flipNone};
        [unroll]for(uint s=0;s<2u;++s){
            [loop]for(int k=1;k<=19&&side[s]>=flipNone;k+=3){
                int2 q=at+along*(s?-k:k);
                float d=flipDepth.Load(int3(q,0));
                if(d>0&&d<flipNone&&flipMotion.Load(int3(q,0)).w>.06)side[s]=d;
            }
            if(side[s]>=flipNone)discard;
        }
        if(abs(side[0]-side[1])>.9)discard;
        return 2*rcp(rcp(side[0])+rcp(side[1]));
    }
    uint n=extent.x*extent.y;
    float cell=asfloat(water.Load(flipBase(n)+FLIP_WINDOW+16u));
    // Separate drops keep their own outline.
    if(flipMotion.Load(int3(at,0)).w<.22*cell)return z;
    float focal=length(VP[1].xyz)*.25/screen.y;       // half-resolution pixels at one metre
    float2 ndc=float2(4*(at.x+.5)*screen.x-1,1-4*(at.y+.5)*screen.y);
    float drop=max(.25,abs(rayAt(ndc).y)*z);          // eye above this point
    // Depth range of one step on a level pool, or on a steep wave.
    float slope=z/focal*(vertical?max(1.4,1.5*z/drop):1.8);
    float reach=clamp(1.05*cell*focal/z,1.,36.);
    int radius=int(ceil(reach));
    int stride=1+radius/13;
    float centre=rcp(z),sum=centre,total=1;
    [loop]for(int k=stride;k<=radius;k+=stride){
        float u=flipDepth.Load(int3(at+along*k,0)),v=flipDepth.Load(int3(at-along*k,0));
        float range=.42*cell+slope*k;
        if(u<=0||v<=0||abs(u-z)>range||abs(v-z)>range)continue;
        float w=exp(-3.2*float(k*k)/(reach*reach));
        sum+=w*(rcp(u)+rcp(v));total+=2*w;
    }
    return total/sum;
}
float FlipSmoothXPS(float4 pos:SV_POSITION):SV_Target{return smoothDepth(int2(pos.xy),int2(1,0),false);}
float FlipSmoothYPS(float4 pos:SV_POSITION):SV_Target{return smoothDepth(int2(pos.xy),int2(0,1),true);}

// AI_NAV_WATER_LACE. Froth is a sheet that opens: round holes of every size
// come up in it one by one and grow while it thins out, until they meet and
// only threads are left. So this is a height over the holes, not a drawing of
// a net: whoever asks cuts it at the level that leaves as much white as there
// is froth. The holes drift with the water. Three sets of them have clocks of
// their own, but all of them make one sheet (the lowest wins): with two nets
// that faded into each other, one was seen lying over the other.
// AI_NAV_WATER_HOLES. The holes lie ready in a picture, 32 x 32 cells of 32
// texels that repeats (HoleTablePS): the height over the nearest hole for its
// size, and how it grows. Worked out in every pixel, nine cells for each of
// nine sets at three points, they were half of what the water surface cost.
Texture2D<float4> holeTable:register(t18);
static const float holeCells=32,holeTexels=32;
float3 holeAt(float2 q){
    int2 c=int2(floor(q));
    float2 f=q-c;
    float3 best=float3(9,0,0);
    [loop]for(uint j=0;j<25u;++j){
        int2 o=int2(j%5u,j/5u)-2;
        uint2 w=uint2(c+o)&uint(holeCells-1);
        uint h=(w.x*0x27d4eb2du)^(w.y*0x165667b1u)^0x9e3779b9u;
        h^=h>>15;h*=0x85ebca6bu;h^=h>>13;h*=0xc2b2ae35u;h^=h>>16;
        uint g=h*0x2c1b3c6du;g^=g>>15;
        float2 d=o+.08+.84*float2(h&65535u,h>>16u)*(1./65536.)-f;
        float r=float(g&1023u)*(1./1024.),size=.24+.56*r*r*r,far=length(d);   // few large ones
        float high=far/size+.55*float((g>>10u)&1023u)*(1./1024.);
        if(high<best.x)best=float3(high,-d/(max(.02,far)*size));
    }
    return best;
}
float4 HoleTablePS(float4 position:SV_POSITION):SV_Target{ // each size the mean of what it covers
    float texel=float(1u<<asuint(VP[0][0]))/holeTexels;
    float3 sum=0;
    [loop]for(uint k=0;k<16u;++k)sum+=holeAt((floor(position.xy)+(float2(k&3u,k>>2u)+.5)*.25)*texel);
    return float4(sum/16,0);
}
// Height and slope over one size of holes, in its own cells. Three sets with
// clocks a third of a turn apart. With three rates all of them started again
// together now and then: no holes, and the whole pool was milk for half a
// second (.47, .39 and .31 meet at 17 s).
float3 frothHoles(float2 p,float2 run,float2 pull,float level,uint seed){
    static const float rate=.39;
    float2 go=run/rate;
    float ends=1.5*saturate(2*length(go)-.1);
    float3 best=float3(9,0,0);
    [unroll]for(uint k=0;k<3u;++k){
        float t=clock*rate+.33333*k,u=frac(t);
        float2 q=p-go*(u-.5)+k*float2(17.3,9.1)+seed*float2(3.7,5.3);
        // Before a set starts again its holes close, if it has moved at all.
        float shut=ends*smoothstep(.5,1,abs(2*u-1));
        // Two of each hole, one a little ahead: drawn out along the current.
        // Turning the pattern itself would tear it where the current bends.
        [unroll]for(uint z=0;z<2u;++z){
            float3 one=holeTable.SampleLevel(waterRepeat,(z?q-pull:q+pull)*(1./holeCells),level).xyz;
            one.x+=shut;
            best=one.x<best.x?one:best;
        }
    }
    return best;
}
// 0 to 1, each value on the same share of the surface: patches of a few
// metres, holes of a metre, a foot and a hand. px is half a pixel in metres.
// The same at two more points, e1 and e2 beside it, by the slope.
float3 frothHeight(float2 at,float2 e1,float2 e2,float2 stream,float px){
    float speed=length(stream);
    float2 pull=stream*(.20*smoothstep(.3,3.,speed)/max(.05,speed));
    float big=waterNoise(at*.62),mid=waterNoise(at*1.9+big),low=waterNoise(at*1.9+31.7);
    float2 bent=at+.22*float2(mid,low)+.05*waterNoise(at*6.3);
    static const float wide[3]={.95,.36,.13};
    float above[3]={0,.16+2*smoothstep(.05,.10,px),.42+2*smoothstep(.015,.035,px)},reach[3]={9,.10,.035};
    float3 h=4;
    [unroll]for(uint k=0;k<3u;++k){
        [branch]if(px<reach[k]){
            float3 one=frothHoles(bent*(1/wide[k]),stream*(1/wide[k]),pull,log2(max(1,2*holeTexels*px/wide[k])),1u+10u*k);
            float2 a=e1*(1/wide[k]),b=e2*(1/wide[k]);
            a*=min(1,.3*rsqrt(max(1.e-6,dot(a,a))));b*=min(1,.3*rsqrt(max(1.e-6,dot(b,b))));
            one=float3(0,dot(a,one.yz),dot(b,one.yz))+one.x+above[k];
            h=one.x<h.x?one:h;
        }
    }
    return smoothstep(.22,1.37,h+.55*(big-.5));
}
// How white it is with so much air in it. Froth of half the density already
// lies in patches with more water than white between them, and where it is
// thin the water shows through: only the ridges are thick.
float3 frothCut(float3 height,float dense,float px){
    // Never closed, never one flat white: a film of bubbles lets the water shine
    // through and is thickest where its threads meet.
    float edge=.22+.5*saturate(4*px),cover=.66*dense*dense,from=1.-(1+edge)*cover;
    return smoothstep(from,from+edge,height)*lerp(.30,1.,saturate((height-from)*1.05));
}
struct FlipPixel {float4 color:SV_Target;float z:SV_Depth;};
// AI_NAV_WATER_ALOFT. The body of the water and the water in the air are drawn
// apart. A lump in the air is half clear, but it wrote its depth: the spray
// and the falling sheets behind it, which come later, ended at its rim, and
// through it one saw the bare rock that stands behind all of them. A hole with
// a hard edge, like a cut-out picture. Now it hides only what is a solid.
FlipPixel flipResolve(float4 pos,bool aloft){
    float2 uv=pos.xy*screen.xy,g=pos.xy*.5-.5;
    int2 c=int2(floor(g)),last=int2(ceil(.5/screen.xy))-1;
    float2 f=g-c;
    int2 near=clamp(int2(pos.xy*.5),0,last);
    float z=flipDepth.Load(int3(near,0));
    // Take the nearest covered texel of the four, then only its own layer.
    [unroll]for(uint k=0;k<4;++k)z=min(z,flipDepth.Load(int3(clamp(c+int2(k&1u,k>>1u),0,last),0)));
    clip(flipNone-z);
    uint n=extent.x*extent.y;
    float cell=asfloat(water.Load(flipBase(n)+FLIP_WINDOW+16u));
    float sum=0,total=0;
    [unroll]for(uint j=0;j<4;++j){
        int2 o=int2(j&1u,j>>1u);
        float d=flipDepth.Load(int3(clamp(c+o,0,last),0));
        float w=(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y);
        if(abs(d-z)<cell+.12*z){sum+=w*rcp(d);total+=w;}
    }
    clip(total-.02);
    z=total/sum;
    float3 ray=rayAt(float2(2*uv.x-1,1-2*uv.y));
    // One-sided disparity differences: keep the flatter side of an edge.
    float focal=length(VP[1].xyz)*.25/screen.y;
    int h=clamp(int(.30*cell*focal/z),1,6);
    float centre=flipDepth.Load(int3(near,0)),centre0=centre;
    centre=centre<flipNone?rcp(centre):rcp(z);
    float4 around=float4(flipDepth.Load(int3(clamp(near+int2(h,0),0,last),0)),
                         flipDepth.Load(int3(clamp(near-int2(h,0),0,last),0)),
                         flipDepth.Load(int3(clamp(near+int2(0,h),0,last),0)),
                         flipDepth.Load(int3(clamp(near-int2(0,h),0,last),0)));
    float4 step=float4(1,-1,1,-1)*(rcp(max(.05,around))-centre);
    float2 grad=float2(abs(step.x)<abs(step.y)?step.x:step.y,abs(step.z)<abs(step.w)?step.z:step.w)/h;
    if(all(around.xy<flipNone)&&abs(around.x-around.y)<cell+.2*z)grad.x=.5*(step.x+step.y)/h;
    if(all(around.zw<flipNone)&&abs(around.z-around.w)<cell+.6*z)grad.y=.5*(step.z+step.w)/h;
    // p = eye + ray(s) / q(s), with q the disparity.
    float q=rcp(z);
    float3 rx=VP[0].xyz/dot(VP[0].xyz,VP[0].xyz)*(4*screen.x),ry=-VP[1].xyz/dot(VP[1].xyz,VP[1].xyz)*(4*screen.y);
    float3 nrm=unit(cross(ry*q-ray*grad.y,rx*q-ray*grad.x));
    if(dot(nrm,ray)>0)nrm=-nrm;
    float3 p=eye.xyz+ray*z;
    float4 motion=flipMotion.SampleLevel(waterLinear,uv,0);
    float thick=motion.w;
    motion.xyz/=max(1.e-4,thick);
    // No bead here, but a depth: a gap that the filter closed.
    if(flipMotion.Load(int3(near,0)).w<=0&&centre0<flipNone)thick=max(thick,.05);
    // Depth of the pool under this point, or of the splash itself.
    uint2 s=uint2(clamp(floor((p.xz-origin)/pitch+.5),0,float2(extent)-1));
    uint i=indexOf(s);
    // Level and depth of the pool here, bilinear between its wet columns.
    // Taken from the nearest one they drew every column as a square.
    float2 at=clamp((p.xz-origin)/pitch,0,float2(extent)-1.001);
    uint k0=indexOf(uint2(at));
    float2 t=frac(at);
    float3 pond=float3(live[i]+waterDepth(i),waterDepth(i),1)*1.e-4;
    [unroll]for(uint m=0;m<4;++m){
        uint j=k0+(m&1u)+extent.x*(m>>1u);
        float h=waterDepth(j);
        pond+=((m&1u)?t.x:1-t.x)*((m>>1u)?t.y:1-t.y)*saturate(10*h)*float3(live[j]+h,h,1);
    }
    float level=pond.x/pond.z,pondDepth=pond.y/pond.z;
    float air=smoothstep(.15,.45,p.y-level);
    clip(aloft?air-.5:.4999-air);
    float body=smoothstep(.9,.25,p.y-level)*pondDepth;
    Flood input=(Flood)0;
    input.clip=float4(pos.xy,0,rcp(z));
    input.p=p;
    float up=max(.16,nrm.y);
    // The solver's foam covers the pool, bilinear between its columns.
    float4 lace=float4(f16tof32(readBits(FOAM,k0)&65535u),f16tof32(readBits(FOAM,k0+1u)&65535u),
        f16tof32(readBits(FOAM,k0+extent.x)&65535u),f16tof32(readBits(FOAM,k0+extent.x+1u)&65535u));
    float pool=lerp(lerp(lace.x,lace.y,t.x),lerp(lace.z,lace.w,t.x),t.y);
    // AI_NAV_WATER_HANDOVER. At the rim this is still the surface of the
    // depth field: its slope, its waves, its current and its depth. The
    // particles' own take over with their share. Two pictures laid over each
    // other would only blur the line; one surface that changes has none.
    float share=particleShare(p.xz)*particleSeam(p.xz,false);
    share=max(share,smoothstep(.15,.5,p.y-level));
    float2 slope=-nrm.xz/up,stream=clamp(motion.xy,-28,28);
    float column=max(1.6*thick,body);
    // The wind and the rings run over all of it, whoever holds the water.
    float2 fine=1.65*surfaceRipples(p.xz,false,z/(2*focal))+2.2*nearRipples(p.xz,z/(2*focal));
    float4 swell=swellAt(p.xz,z/(2*focal))*smoothstep(1.2,.4,p.y-level);
    // The parcels are lifted by all that they can hold (FlipVS); the slopes
    // of the shorter waves are added here.
    float grain=asfloat(water.Load(flipBase(n)+FLIP_WINDOW+16u));
    swell.yz=1.5*swell.yz-swellAt(p.xz,grain).yz*smoothstep(1.2,.4,p.y-level);
    slope+=fine*lerp(1,.6,share)+swell.yz;
    [branch]if(share<.99){
        float4 tops,deep=0;
        float2 sheet=0;float wet4=0;
        [unroll]for(uint q=0;q<4;++q){
            uint j=k0+(q&1u)+extent.x*(q>>1u);
            float h=waterDepth(j),w=((q&1u)?t.x:1-t.x)*((q>>1u)?t.y:1-t.y);
            bool pooled=h>=.05&&abs(live[j]+h-level)<pitch;
            tops[q]=pooled?live[j]+h:level;
            if(pooled){deep+=w*float4(h,waterField((waterFields>>8)&255u,j),waterField((waterFields>>16)&255u,j),0);wet4+=w;}
        }
        sheet=float2(lerp(tops.y-tops.x,tops.w-tops.z,t.y),lerp(tops.z-tops.x,tops.w-tops.y,t.x))/pitch;
        sheet+=fine+swell.yz;
        slope=lerp(sheet,slope,share);
        if(wet4>.05){
            deep/=wet4;
            stream=lerp(deep.yz,stream,share);
            column=lerp(deep.x,column,share);
        }
    }
    input.flow=float4(stream,max(.02,column),0); // siltAt fills in the fines
    input.slope=float3(slope,saturate(max(pool*smoothstep(1.2,.3,p.y-level),.5*motion.z*lerp(.4,1.,share))));
    input.shore=float2(1,1);
    input.roof=2u;beadWater=true;
    WetPixel wet=WaterPS(input);
    // Fade into the flood sheet over the seam, slightly in front of it.
    float fade=particleFade(p.xz);
    float seam=particleSeam(p.xz,true)*fade*fade*(3-2*fade);
    // Water in the air has no seam: it crosses the rim as it is.
    seam=max(seam,smoothstep(.12,.45,p.y-level));
    float alpha=flipCover*seam*saturate(32.*thick)*saturate(total*1.7);
    // Aerated water scatters: it hides the refraction behind it.
    float white=.88*smoothstep(.16,.8,motion.z);
    // Froth is never one white sheet: it lies in patches with dark water
    // between them, down to a hand's breadth, and where it is thick it is a
    // rough body with a sunny and a shady side. It drifts along.
    float body2=1;
    [branch]if(white>.02&&p.y-level<1.){
        float px=z/(2*focal);
        float2 toSun=unit(float3(sun.x,.001,sun.z)).xz;
        float cover=smoothstep(.10,.95,motion.z);
        float3 lace=frothHeight(p.xz,.045*toSun,.15*toSun,stream,px);
        float patch=lace.x,lee=min(lace.y,lace.z);
        float veins=frothCut(lace,cover,px).x;
        float low=1-smoothstep(.4,1.,p.y-level);
        white=lerp(white,.94*veins,low);
        body2=lerp(1,lerp(.66,1.10,saturate(1.6*patch-.3))*clamp(1+2.4*(patch-lee),.62,1.30),low);
    }
    // Water that is pushed along a solid froths where it touches it.
    [branch]if(p.y-level<.6){
        float gap=depthAt(uv)-z;
        [branch]if(gap<.2){
            float3 wall=eye.xyz+ray*(z+gap);
            float rub=smoothstep(.2,.03,gap)*smoothstep(.1,.7,length(motion.xy))*(wall.y>live[i]+.3?1:0);
            white=max(white,.8*rub*smoothstep(.30,.68,noise2(p.xz*21.-stream*clock*.6)+.3*rub));
        }
    }
    // Does the line of sight go on into the flood sheet?
    float2 beyond=p.xz+ray.xz*(max(0,p.y-level)/max(.12*length(ray),-ray.y));
    // Only just above the water, where both are one surface. Water in the air
    // is drawn whole: left to the sheet behind it, a column was cut off along
    // the far rim of the window, a straight line that never moved.
    float lift=(1-air)*smoothstep(.15,.5,p.y-level)*(1-smoothstep(0.,flipSeam,particleRim(beyond)))*(ray.y<0?1:0);
    // In the air all that stands behind it has been drawn by now, the lake as
    // well: through a thin sheet one sees that, not the dry bed of the lake.
    if(aloft)lift=1;
    // In the air light comes into it from all sides: a jet has no dark side.
    [branch]if(aloft&&white>.02){
        flipFoam=whiteWater(p,unit(nrm+float3(0,1.6,0)),.2);
        // Rough down to a hand's breadth, by the pattern of its parcels.
        white=.88*smoothstep(.25,1.05,motion.z);
        body2=lerp(.80,1.06,smoothstep(.4,1.2,motion.z));
    }
    float3 colour=lerp(max(0,wet.color.rgb-lift*flipThrough),flipFoam*(1.08*body2),white);
    float solid=1-lift*flipClear*(1-white);
    clip(alpha-.02);
    FlipPixel o;
    o.color=float4(colour*alpha,alpha*solid);
    // Where it starts it lies in the flood sheet. A step in the depth, however
    // small, draws a dark hairline there: the contact shading takes it for an
    // edge. From there it rises to where the particles are, a little in front
    // of the sheet as long as both are drawn.
    float flat=ray.y<-.02?(level-eye.y)/ray.y:z;
    flat=clamp(flat,z-2,z+2);
    float own=smoothstep(.05,.8,seam*share);
    o.z=saturate(screen.z+screen.w/max(.1,lerp(flat,z,own)-.2*smoothstep(0,.5,seam)*(1-seam*share)));
    return o;
}
FlipPixel FlipResolvePS(float4 pos:SV_POSITION){return flipResolve(pos,false);}
FlipPixel FlipAloftPS(float4 pos:SV_POSITION){return flipResolve(pos,true);}  // no depth is written

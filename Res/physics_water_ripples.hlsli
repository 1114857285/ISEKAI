// A local band of surface waves on each exposed sheet. Pages belong
// to the previous and current shallow-water states. Page numbers are
// transient, and the world column/layer is always verified before reuse.
// Storage is independent of the camera and resolution of the display.
uint rippleIndex(uint i,bool roof,uint ping){
    uint pair=state.Load(4*((WAVE_MAP+ping)*cells()+i));
    return (pair>>(roof?16u:0u))&65535u;
}
#if defined(CROWN_WAVE_LINKS)
uint4 waveLinksOf(uint i,bool roof);
#endif
void reserveWave(uint i){
    bool a=!floorSolid(i)&&F(hIn,i)>.019;
    bool b=hasUpper(i)&&F(OVER+hIn,i)>.019;
    uint pair=0;
    if(a||b){
        uint first;
        state.InterlockedAdd(waveCounter(cells()),a&&b?2u:1u,first);
        if(a&&first<wavePages){
            state.Store(waveOwner(cells(),hOut,first),i);
#if defined(CROWN_WAVE_LINKS)
            state.Store4(waveLinks(cells(),first),waveLinksOf(i,false));
#endif
            pair=++first;
        }
        if(b&&first<wavePages){
            state.Store(waveOwner(cells(),hOut,first),i|waterTileTop);
#if defined(CROWN_WAVE_LINKS)
            state.Store4(waveLinks(cells(),first),waveLinksOf(i,true));
#endif
            pair|=(first+1u)<<16u;
        }
    }
    state.Store(4*((WAVE_MAP+hOut)*cells()+i),pair);
}
// Both the fine solver and the signal generator use the same open
// faces. Include the bridge sill even if both storage cells are wet.
bool waveOpen(uint i,uint j,bool roof){
    if(i==j)return false;
    float a=F((roof?OVER:0)+hIn,i),b=F((roof?OVER:0)+hIn,j);
    if(min(a,b)<=.019)return false;
    if(roof){
        if(!hasUpper(i)||!hasUpper(j))return false;
        float x=upperY(i),z=upperY(j);
        float lip=sillAt(min(i,j),max(i,j)-min(i,j)==1?OVER_X:OVER_Z);
        return min(x+a,z+b)>max(max(x,z),lip);
    }
    if(floorSolid(i)||floorSolid(j))return false;
    if(sideWall(i,j,max(i,j)-min(i,j)==1u))return false;
#if defined(CROWN_WAVE_LIVELY)
    // A sheet that runs down a slope is one sheet, though it is thinner than
    // the ground falls within a column (.25 m on 8 degrees). Taken as closed,
    // these faces cut it into tiles with a level of their own. Up to 22 degrees.
    if(min(a,b)>.05&&abs(ground[i]-ground[j])<.4*pitch)return true;
#endif
    return min(lowerLevel(i,a),lowerLevel(j,b))>max(ground[i],ground[j]);
}
// A landing withdraws local vertical velocity and pushes the rim up.
// All transfers are signed pairs of identical integers. No net downward
// forcing can build up when thousands of parcels land simultaneously.
// 12 fractional bits leave room even for both full pools in one sample.
static const float kickScale=4096.;
void waveKick(uint ix,int k){
    uint ignored;
    state.InterlockedAdd(waveForce(cells(),ix),asuint(k),ignored);
}
int pushTo(uint i,bool roof,uint page,int2 d,int kick){
    if(!kick)return 0;
    [branch]if(any(uint2(d)>=8u)){
        int2 step=int2(d.x<0?-1:d.x>=8?1:0,d.y<0?-1:d.y>=8?1:0);
        int2 dest=int2(i%nx,i/nx)+step;
        if(any(uint2(dest)-uint2(x0,z0)>=uint2(wx,wz)))return 0;
        uint j=at(dest.x,dest.y);
        page=rippleIndex(j,roof,hOut);
        if(!page||!waveOpen(i,j,roof))return 0;
        d-=step*8;
    }
    waveKick((page-1u)*64u+uint(d.x+8*d.y),kick);
    return kick;
}
#if defined(CROWN_WAVE_LINKS)
#include "physics_water_drip.hlsli"
#endif
void rippleContact(uint i,bool roof,float2 pos,float impact){
    uint page=rippleIndex(i,roof,hOut);
    if(!page||impact<.001)return;
    float2 local=(pos-float2(originX,originZ))/pitch-float2(i%nx,i/nx);
    int2 d=int2(clamp(floor(8*(local+.5)),0,7));
    int kick=(int)round(.25*kickScale*impact);
    int sent=0;
    [loop]for(uint k=0;k<4u;++k){
        int2 ray=k<2u?int2(k?2:-2,0):int2(0,k==2?2:-2);
        sent+=pushTo(i,roof,page,d+ray,kick);
    }
    if(sent)waveKick((page-1u)*64u+uint(d.x+8*d.y),-sent);
}
// Discrete divergence of a compact radial displacement. The inside of
// the crown moves down and the outside moves up. Each face is evaluated
// once, including interfaces between two unrelated physical pages.
void pressureRim(uint i,bool roof,float2 delta,float radius,float speed,float strength){
    uint page=rippleIndex(i,roof,hOut);
    if(!page)return;
    float dx=pitch*.125;
    float width=clamp(.23*radius,3.*dx,2.72);
    float reach=max(.57*pitch,radius+.34*pitch);
    if(abs(length(delta)-reach)>width+.75*pitch)return;
    float magnitude=kickScale*min(10.,speed*.51)*strength;
    [loop]for(uint k=0;k<64u;++k){
        int2 d=int2(k&7u,k>>3u);
        float2 mid=delta+(float2(d)-3.5)*dx;
        float2 u=mid+float2(.5*dx,0),w=mid+float2(0,.5*dx);
        float fx=RingFlux(length(u),reach,width,dx)*u.x;
        float fz=RingFlux(length(w),reach,width,dx)*w.y;
        int sent=pushTo(i,roof,page,d+int2(1,0),(int)round(magnitude*fx));
        sent+=pushTo(i,roof,page,d+int2(0,1),(int)round(magnitude*fz));
        if(sent)waveKick((page-1u)*64u+k,-sent);
    }
}
float2 wavePrevious(uint i,bool roof,uint offset){
    uint page=rippleIndex(i,roof,hIn);
    if(!page)return 0;
    if(state.Load(waveOwner(cells(),hIn,page-1u))!=(i|(roof?waterTileTop:0u)))return 0;
    return unpackValues(state.Load(waveState(cells(),hIn,(page-1u)*64u+offset)));
}
float2 waveEdge(uint i,uint j,bool roof,uint offset,float2 ghost){
    if(!waveOpen(i,j,roof))return ghost;
    return wavePrevious(j,roof,offset);
}
#if defined(CROWN_WAVE_LINKS)
// AI_NAV_WATER_WAVE_LINKS. Faces resolves, in cell order, the previous
// page of each new page and of its four neighbours, plus the owner, in
// one 16-byte record. SpreadWaves then reads one record per page instead
// of a dependent chain per edge thread (PIX: the chains, not the reads,
// set its time). waveClosed: a closed face mirrors the page; zero: an
// open face without a previous page reads still water. Every input of
// waveOpen and wavePrevious is fixed between Faces and SpreadWaves.
static const uint waveClosed=65535u;
uint previousPage(uint i,bool roof){
    uint page=rippleIndex(i,roof,hIn);
    if(!page||state.Load(waveOwner(cells(),hIn,page-1u))!=(i|(roof?waterTileTop:0u)))return 0;
    return page;
}
uint sideLink(uint i,uint j,bool roof){return waveOpen(i,j,roof)?previousPage(j,roof):waveClosed;}
uint4 waveLinksOf(uint i,bool roof){
    uint x=i%nx;
    uint a=sideLink(i,x?i-1:i,roof),b=sideLink(i,x+1<nx?i+1:i,roof);
    uint c=sideLink(i,i>=nx?i-nx:i,roof),d=sideLink(i,i+nx<cells()?i+nx:i,roof);
    return uint4(previousPage(i,roof),a|(b<<16u),c|(d<<16u),i|(roof?waterTileTop:0u));
}
float2 linkedWave(uint page,uint offset,float2 ghost){
    if(page==waveClosed)return ghost;
    return page?unpackValues(state.Load(waveState(cells(),hIn,(page-1u)*64u+offset))):0;
}
#endif
#if defined(CROWN_WAVE_LIVELY)
// AI_NAV_WATER_WAVE_LIVELY (test build). Value noise, smooth in space and
// time, so the flow source below makes coherent wave trains instead of
// noise at the sample spacing.
float livelyHash(int3 p){
    uint n=uint(p.x)*73856093u^uint(p.y)*19349663u^uint(p.z)*83492791u;
    n^=n>>13;n*=0x5bd1e995u;n^=n>>15;
    return float(n&0xffffu)*(1./65535.);
}
float livelyNoise(float3 q){
    int3 c=int3(floor(q));float3 f=q-floor(q);f=f*f*(3-2*f);
    float a=lerp(livelyHash(c),livelyHash(c+int3(1,0,0)),f.x),b=lerp(livelyHash(c+int3(0,1,0)),livelyHash(c+int3(1,1,0)),f.x);
    float e=lerp(livelyHash(c+int3(0,0,1)),livelyHash(c+int3(1,0,1)),f.x),g=lerp(livelyHash(c+int3(0,1,1)),livelyHash(c+int3(1,1,1)),f.x);
    return lerp(lerp(a,b,f.y),lerp(e,g,f.y),f.z)*2-1;
}
// Strain and vorticity of the coarse current, by central differences over
// wet neighbours only: a dry bank has no current, and differencing against
// it would raise glints along every shoreline instead of in the stream.
uint livelyWet(uint i,uint j,bool roof){return F((roof?OVER:0)+hOut,j)>.05?j:i;}
float livelyShear(uint i,bool roof){
    uint x=i%nx;
    uint west=livelyWet(i,x?i-1:i,roof),east=livelyWet(i,x+1<nx?i+1:i,roof);
    uint south=livelyWet(i,i>=nx?i-nx:i,roof),north=livelyWet(i,i+nx<cells()?i+nx:i,roof);
    uint U=roof?TOP_U+hOut:uOut,W=roof?TOP_W+hOut:wOut;
    float k=.5/pitch;
    float dudx=(F(U,east)-F(U,west))*k,dwdz=(F(W,north)-F(W,south))*k;
    float dudz=(F(U,north)-F(U,south))*k,dwdx=(F(W,east)-F(W,west))*k;
    return sqrt(dudx*dudx+dwdz*dwdz+.5*(dudz+dwdx)*(dudz+dwdx))+.5*abs(dudz-dwdx);
}
#endif
#if defined(CROWN_WAVE_LINKS)
// Once per frame: publish the window and clear the cells that scrolled in.
// x0,z0: origin cell (as int); wx: nonzero when active; tracer.xy: the
// previous origin; tracer.z: cell size. region: one test parcel (position
// xz, cubic metres, downward speed), through the same path as a real one.
[numthreads(8,8,1)]
void NearScroll(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=nearSide))return;
    const int side=int(nearSide);
    int2 o=int2(asint(x0),asint(z0));
    bool on=wx!=0u;
    if(!any(id.xy))state.Store4(nearBase(cells()),uint4(on?1u:0u,asuint(o.x),asuint(o.y),asuint(tracer.z)));
    if(!on)return;
    if(!any(id.xy)&&region.z>0)nearSplash(region.xy,region.z,region.w);
    int2 s=int2(id.xy);
    int2 w=o+((s-o)%side+side)%side;
    int2 prev=int2(tracer.xy);
    if(all(w>=prev)&&all(w<prev+side))return;
    uint slot=uint(s.x)+nearSide*uint(s.y);
    state.Store(nearCell(cells(),0u,slot),0);state.Store(nearCell(cells(),1u,slot),0);state.Store(nearCell(cells(),2u,slot),0);
}
// AI_NAV_WATER_NEAR_DISPERSION. Deep-water waves obey w^2=g|k|: long waves
// outrun short ones, and one drop spreads into a train of rings. A plain
// wave equation moves every length at one speed and yields a single ring.
// After Tessendorf's iWave, |k| is a convolution of the height; this kernel
// is a least-squares fit to |k| itself (per cell), within 4% for 0.13-0.45 m
// and 0.3% between directions, so rings stay round and keep their speed.
static const float nearRise[49]={
    2.171808,-0.294917,-0.020326,-0.003480,-0.007624,0.000212,-0.001693,
    -0.294917,-0.149858,0.001295,-0.007743,-0.005432,-0.000677,-0.000799,
    -0.020326,0.001295,0.002030,-0.012778,-0.000008,-0.002652,0.000000,
    -0.003480,-0.007743,-0.012778,-0.004148,0.000626,-0.001865,0.000000,
    -0.007624,-0.005432,-0.000008,0.000626,-0.003083,0.000000,0.000000,
    0.000212,-0.000677,-0.002652,-0.001865,0.000000,0.000000,0.000000,
    -0.001693,-0.000799,0.000000,0.000000,0.000000,0.000000,0.000000};
static const uint nearApron=6u,nearTileSide=28u;
groupshared float2 nearTile[784];
float2 nearPrevious(int2 w,int2 o){
    if(any(w<o)||any(w>=o+int(nearSide)))return 0;
    return unpackValues(state.Load(nearCell(cells(),hIn,nearSlot(w))));
}
int nearColumn(float2 p){
    int2 c=int2(round((p-float2(originX,originZ))/pitch));
    return any(c<0)||any(c>=int2(nx,nz))?-1:int(at(uint(c.x),uint(c.y)));
}
// Current at a point, bilinear over wet coarse columns.
float2 nearCurrent(float2 p){
    float2 q=(p-float2(originX,originZ))/pitch,f=frac(q),sum=0;
    float weight=0;
    [unroll]for(uint k=0;k<4u;++k){
        int2 d=int2(k&1u,k>>1u),c=int2(floor(q))+d;
        if(any(c<0)||any(c>=int2(nx,nz)))continue;
        uint i=at(uint(c.x),uint(c.y));
        if(floorSolid(i)||F(hOut,i)<.05)continue;
        float a=(d.x?f.x:1-f.x)*(d.y?f.y:1-f.y);
        sum+=a*float2(F(uOut,i),F(wOut,i));weight+=a;
    }
    return weight>.001?sum/weight:0;
}
[numthreads(16,16,1)]
void NearWaves(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID,uint lane:SV_GroupIndex){
    if(any(group.xy*16u>=nearSide))return;
    uint4 head=state.Load4(nearBase(cells()));
    const int side=int(nearSide);
    int2 o=int2(asint(head.y),asint(head.z));
    float dx=asfloat(head.w);
    // Storage wraps, but the window origin is a multiple of the tile, so a
    // tile is one contiguous patch of world cells.
    int2 first=o+((int2(group.xy*16u)-o)%side+side)%side;
    // The current carries the patch by whole cells, dithered in time: the
    // mean drift is exact and nothing is smeared by interpolation.
    float2 drift=nearCurrent((float2(first)+8)*dx)*(dt/dx);
    if(dot(drift,drift)<1.e-5)drift=0;
    int2 shift=int2(floor(drift+frac(float(unused0)*float2(.7548777,.5698403))));
    [loop]for(uint k=lane;k<784u;k+=256u){
        int2 cell=first-int(nearApron)+int2(k%nearTileSide,k/nearTileSide)-shift;
        nearTile[k]=head.x?nearPrevious(cell,o):0;
    }
    GroupMemoryBarrierWithGroupSync();
    if(!head.x)return;
    int2 w=first+int2(thread.xy);
    uint slot=nearSlot(w);
    uint forceAt=nearCell(cells(),2u,slot);
    float impulse=asint(state.Load(forceAt))*(1./kickScale);
    state.Store(forceAt,0);
    uint outAt=nearCell(cells(),hOut,slot);
    int i=nearColumn((float2(w)+.5)*dx);
    float h=i<0?0:F(hOut,uint(i));
    if(h<.02||floorSolid(uint(i))){state.Store(outAt,0);return;}
    uint middle=(thread.y+nearApron)*nearTileSide+thread.x+nearApron;
    float2 here=nearTile[middle];
    float2 lap=nearTile[middle-1u]+nearTile[middle+1u]+nearTile[middle-nearTileSide]+nearTile[middle+nearTileSide]-4*here;
    float rise=0;
    [unroll]for(uint z=0;z<13u;++z)[unroll]for(uint x=0;x<13u;++x){
        uint row=z<6u?6u-z:z-6u,column=x<6u?6u-x:x-6u;
        if(nearRise[row*7u+column]!=0)
            rise+=nearRise[row*7u+column]*nearTile[middle+z*nearTileSide+x-6u*nearTileSide-6u].x;
    }
    // Films keep the shallow limit c^2=gh.
    float pull=lerp(gravity*h*lap.x/(dx*dx),-gravity*rise/dx,smoothstep(.04,.16,h));
    int edge=min(min(w.x-o.x,o.x+side-1-w.x),min(w.y-o.y,o.y+side-1-w.y));
    float sponge=8.*saturate(1.-float(edge)/24.);
    // Surface damping plus viscosity, which only the shortest waves feel.
    float decay=rcp(1.+dt*(.12+sponge));
    float v=(here.y+dt*(pull+.0012*lap.y/(dx*dx))+clamp(impulse,-4.,4.))*decay;
    float eta=clamp(here.x+dt*v,-.12,.12);
    state.Store(outAt,packValues(float2(eta,clamp(v,-3.,3.))));
}
#endif
#if defined(CROWN_WAVE_LIVELY)&&defined(CROWN_WAVE_LINKS)
// AI_NAV_WATER_WAVE_READS. Whatever a page needs from memory is asked for at
// once, and only then waited for: its links and the count first, then its own
// samples, the rims of the four beside it, the pushes, and the 5 x 5 columns
// around it. One after the other, as below, each page stood still for six
// round trips, three quarters of the time; and nine columns each fetched
// their neighbours for the same shear.
groupshared float2 waveTile[64],waveRaise[9];
groupshared float3 waveColumn[25];               // depth and current
bool waveKnown(uint page){return page&&page!=waveClosed;}
[numthreads(8,8,1)]
void SpreadWaves(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID,uint lane:SV_GroupIndex){
    uint slot=group.x,index=64u*slot+lane;
    uint4 links=state.Load4(waveLinks(cells(),slot));
    uint count=state.Load(waveCounter(cells()));
    bool active=slot<count;
    uint i=links.w&~waterTileTop,address=waveForce(cells(),index);
    bool roof=(links.w&waterTileTop)!=0;
    uint4 page=uint4(links.y&65535u,links.y>>16u,links.z&65535u,links.z>>16u),rim=0;
    uint own=0,kick=0;
    uint3 column=0;
    [branch]if(active){
        uint first=waveState(cells(),hIn,0);
        if(waveKnown(links.x))own=state.Load(first+4u*((links.x-1u)*64u+lane));
        if(thread.x==0u&&waveKnown(page.x))rim.x=state.Load(first+4u*((page.x-1u)*64u+lane+7u));
        if(thread.x==7u&&waveKnown(page.y))rim.y=state.Load(first+4u*((page.y-1u)*64u+lane-7u));
        if(thread.y==0u&&waveKnown(page.z))rim.z=state.Load(first+4u*((page.z-1u)*64u+lane+56u));
        if(thread.y==7u&&waveKnown(page.w))rim.w=state.Load(first+4u*((page.w-1u)*64u+lane-56u));
        kick=state.Load(address);
        if(lane<25u){
            int2 to=clamp(int2(i%nx,i/nx)+int2(lane%5u,lane/5u)-2,0,int2(nx,nz)-1);
            uint j=at(to.x,to.y);
            column=uint3(state.Load(4*(((roof?OVER:0)+hOut)*cells()+j)),
                         state.Load(4*((roof?TOP_U+hOut:uOut)*cells()+j)),
                         state.Load(4*((roof?TOP_W+hOut:wOut)*cells()+j)));
        }
    }
    float2 here=waveKnown(links.x)?unpackValues(own):0;
    waveTile[lane]=here;
    if(lane<25u)waveColumn[lane]=asfloat(column);
    GroupMemoryBarrierWithGroupSync();
    // What raises waves is known per column. Taken as one number for its 3 m
    // it made each column of a thin sheet a tile with a tilt of its own; so
    // it is shared with the eight around, and every sample has its own mean.
    if(active&&lane<9u){
        uint m=lane%3u+1u+5u*(lane/3u+1u);
        float3 mid=waveColumn[m],west=waveColumn[m-1u],east=waveColumn[m+1u],south=waveColumn[m-5u],north=waveColumn[m+5u];
        // Strain and vorticity as in livelyShear: over wet neighbours only.
        if(west.x<=.05)west=mid;if(east.x<=.05)east=mid;if(south.x<=.05)south=mid;if(north.x<=.05)north=mid;
        float2 x=(east.yz-west.yz)*(.5/pitch),z=(north.yz-south.yz)*(.5/pitch);
        float shear=sqrt(x.x*x.x+z.y*z.y+.5*(z.x+x.y)*(z.x+x.y))+.5*abs(z.x-x.y);
        waveRaise[lane]=smoothstep(.1,.4,mid.x)*float2(min(shear,4.),windShare(length(mid.yz)));
    }
    GroupMemoryBarrierWithGroupSync();
    if(!active)return;
    // A closed face shows the sample itself, a dry one nothing.
    float2 a=thread.x?waveTile[lane-1u]:page.x==waveClosed?here:page.x?unpackValues(rim.x):0;
    float2 b=thread.x<7u?waveTile[lane+1u]:page.y==waveClosed?here:page.y?unpackValues(rim.y):0;
    float2 c=thread.y?waveTile[lane-8u]:page.z==waveClosed?here:page.z?unpackValues(rim.z):0;
    float2 d=thread.y<7u?waveTile[lane+8u]:page.w==waveClosed?here:page.w?unpackValues(rim.w):0;
    float impulse=asint(kick)*(1./kickScale);
    if(kick)state.Store(address,0);
    float dx=pitch*.125;
    float h=waveColumn[12].x;
    float2 current=waveColumn[12].yz;
    float2 wind=current*(dt/dx);
    wind*=min(1.,.30/max(.001,abs(wind.x)+abs(wind.y)));
    float2 advect=abs(wind.x)*((wind.x>0?a:b)-here)+abs(wind.y)*((wind.y>0?c:d)-here);
    // Linear gravity-wave dispersion near a finite wavelength band.
    // In shallow films recover c²=g h. The long wave and all net mass
    // live exclusively on the coarse finite-volume grid.
    // This grid holds waves of 1.5 to 9 m. On deep water they travel at
    // sqrt(g/k), 1.5 to 3.7 m/s, not at the 7.5 m/s of a long wave on a
    // 6 m pool. One speed for the band, that of a 4.5 m wave; a film still
    // gives sqrt(g h).
    float c2=min(gravity*tanh(1.396*h)/1.396,.19*dx*dx/(dt*dt));
    float lap=a.x+b.x+c.x+d.x-4*here.x;
    // Ripples last long enough to travel and interfere, and the current
    // itself raises them where it shears (behind piers, where streams
    // meet, along walls), not only drops and falls.
    float spring=3.05*saturate(h*.5); // keeps the long wave on the coarse grid
    // Films on a bank keep the original strong damping and no source, or
    // reflections there pile up into glints along every shoreline.
    float open=smoothstep(.1,.4,h);
    float decay=rcp(1.+dt*lerp(.57+.076*length(current),.16+.05*length(current),open));
    float2 spot=float2(originX,originZ)+pitch*float2(i%nx,i/nx)+(float2(thread.xy)-3.5)*dx;
    float2 part=(float2(thread.xy)-3.5)*.125+1;
    uint2 base=uint2(part);part-=base;
    uint first=base.x+3u*base.y;
    float2 raise=lerp(lerp(waveRaise[first],waveRaise[first+1u],part.x),
                      lerp(waveRaise[first+3u],waveRaise[first+4u],part.x),part.y);
    float seconds=float(unused0)*dt;
    float source=3.2*raise.x*livelyNoise(float3(spot*.93,seconds*1.7));
    // AI_NAV_WATER_WIND. The wind acts on the height itself: patches of
    // pressure ride over the pool a little faster than the waves, and the
    // waves that keep pace with them grow (Phillips 1957). They are waves
    // like any other: they cross, reflect from the banks, and are higher on
    // the lee side. Slope about .023 rms on a still pool after 15 s.
    float breeze=raise.y;
    [branch]if(breeze>.01){
        float2 q=spot-windWay*(3.*seconds);
        source+=.12*breeze*(livelyNoise(float3(q*.5,seconds*.5))
            +.7*livelyNoise(float3((float2(.8*q.x+.6*q.y,.8*q.y-.6*q.x)+17.3)*.95,seconds*.7+9.)));
    }
    float v=(here.y+advect.y+dt*(c2*lap/(dx*dx)-spring*here.x+source)+clamp(impulse,-8.,8.))*decay;
    float cap=min(.76,.32*h);
    float eta=clamp(here.x+advect.x+dt*v,-cap,cap);
    float2 slope=float2(b.x-a.x,d.x-c.x)*(.5/dx);
    if(h<.019){eta=0;v=0;slope=0;}
    state.Store(waveState(cells(),hOut,index),packValues(float2(eta,clamp(v,-9.,9.))));
    state.Store(waveNormal(cells(),index),packValues(slope));
}
#else
groupshared float2 waveTile[64],waveRaise[9];
[numthreads(8,8,1)]
void SpreadWaves(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID,uint lane:SV_GroupIndex){
    uint slot=group.x;
    bool active=slot<state.Load(waveCounter(cells()));
    uint i=0;bool roof=false;float2 here=0;
#if defined(CROWN_WAVE_LINKS)
    uint4 links=0;
    [branch]if(active){
        links=state.Load4(waveLinks(cells(),slot));
        i=links.w&~waterTileTop;roof=(links.w&waterTileTop)!=0;
        here=linkedWave(links.x,lane,0);
    }
#else
    [branch]if(active){
        uint owner=state.Load(waveOwner(cells(),hOut,slot));
        i=owner&~waterTileTop;roof=(owner&waterTileTop)!=0;
        here=wavePrevious(i,roof,lane);
    }
#endif
    waveTile[lane]=here;
#if defined(CROWN_WAVE_LIVELY)
    // What raises waves is known per column. Taken as one number for its 3 m
    // it made each column of a thin sheet a tile with a tilt of its own; so
    // it is shared with the eight around, and every sample has its own mean.
    [branch]if(active&&lane<9u){
        int2 to=clamp(int2(i%nx,i/nx)+int2(lane%3u,lane/3u)-1,0,int2(nx,nz)-1);
        uint j=at(to.x,to.y);
        float deep=smoothstep(.1,.4,F((roof?OVER:0)+hOut,j));
        waveRaise[lane]=deep<=0?0:deep*float2(min(livelyShear(j,roof),4.),
            windShare(length(float2(F(roof?TOP_U+hOut:uOut,j),F(roof?TOP_W+hOut:wOut,j)))));
    }
#endif
    GroupMemoryBarrierWithGroupSync();
    if(!active)return;
    float2 a,b,c,d;
#if defined(CROWN_WAVE_LINKS)
    [branch]if(thread.x)a=waveTile[lane-1];else a=linkedWave(links.y&65535u,lane+7,here);
    [branch]if(thread.x<7)b=waveTile[lane+1];else b=linkedWave(links.y>>16u,lane-7,here);
    [branch]if(thread.y)c=waveTile[lane-8];else c=linkedWave(links.z&65535u,lane+56,here);
    [branch]if(thread.y<7)d=waveTile[lane+8];else d=linkedWave(links.z>>16u,lane-56,here);
#else
    uint x=i%nx;
    [branch]if(thread.x)a=waveTile[lane-1];else a=waveEdge(i,x?i-1:i,roof,lane+7,here);
    [branch]if(thread.x<7)b=waveTile[lane+1];else b=waveEdge(i,x+1<nx?i+1:i,roof,lane-7,here);
    [branch]if(thread.y)c=waveTile[lane-8];else c=waveEdge(i,i>=nx?i-nx:i,roof,lane+56,here);
    [branch]if(thread.y<7)d=waveTile[lane+8];else d=waveEdge(i,i+nx<cells()?i+nx:i,roof,lane-56,here);
#endif
    uint index=64u*slot+lane;
    uint address=waveForce(cells(),index);
    float impulse=asint(state.Load(address))*(1./kickScale);
    state.Store(address,0);
    float dx=pitch*.125;
    float h=F((roof?OVER:0)+hOut,i);
    float2 current=float2(F(roof?TOP_U+hOut:uOut,i),F(roof?TOP_W+hOut:wOut,i));
    float2 wind=current*(dt/dx);
    wind*=min(1.,.30/max(.001,abs(wind.x)+abs(wind.y)));
    float2 advect=abs(wind.x)*((wind.x>0?a:b)-here)+abs(wind.y)*((wind.y>0?c:d)-here);
    // Linear gravity-wave dispersion near a finite wavelength band.
    // In shallow films recover c²=g h. The long wave and all net mass
    // live exclusively on the coarse finite-volume grid.
#if defined(CROWN_WAVE_LIVELY)
    // This grid holds waves of 1.5 to 9 m. On deep water they travel at
    // sqrt(g/k), 1.5 to 3.7 m/s, not at the 7.5 m/s of a long wave on a
    // 6 m pool. One speed for the band, that of a 4.5 m wave; a film still
    // gives sqrt(g h).
    float c2=min(gravity*tanh(1.396*h)/1.396,.19*dx*dx/(dt*dt));
#else
    float c2=min(min(gravity*h,83.),.19*dx*dx/(dt*dt));
#endif
    float lap=a.x+b.x+c.x+d.x-4*here.x;
#if defined(CROWN_WAVE_LIVELY)
    // Ripples last long enough to travel and interfere, and the current
    // itself raises them where it shears (behind piers, where streams
    // meet, along walls), not only drops and falls.
    float spring=3.05*saturate(h*.5); // keeps the long wave on the coarse grid
    // Films on a bank keep the original strong damping and no source, or
    // reflections there pile up into glints along every shoreline.
    float open=smoothstep(.1,.4,h);
    float decay=rcp(1.+dt*lerp(.57+.076*length(current),.16+.05*length(current),open));
    float2 spot=float2(originX,originZ)+pitch*float2(i%nx,i/nx)+(float2(thread.xy)-3.5)*dx;
    float2 part=(float2(thread.xy)-3.5)*.125+1;
    uint2 base=uint2(part);part-=base;
    uint first=base.x+3u*base.y;
    float2 raise=lerp(lerp(waveRaise[first],waveRaise[first+1u],part.x),
                      lerp(waveRaise[first+3u],waveRaise[first+4u],part.x),part.y);
    float seconds=float(unused0)*dt;
    float source=3.2*raise.x*livelyNoise(float3(spot*.93,seconds*1.7));
    // AI_NAV_WATER_WIND. The wind acts on the height itself: patches of
    // pressure ride over the pool a little faster than the waves, and the
    // waves that keep pace with them grow (Phillips 1957). They are waves
    // like any other: they cross, reflect from the banks, and are higher on
    // the lee side. Slope about .023 rms on a still pool after 15 s.
    float breeze=raise.y;
    [branch]if(breeze>.01){
        float2 q=spot-windWay*(3.*seconds);
        source+=.12*breeze*(livelyNoise(float3(q*.5,seconds*.5))
            +.7*livelyNoise(float3((float2(.8*q.x+.6*q.y,.8*q.y-.6*q.x)+17.3)*.95,seconds*.7+9.)));
    }
    float v=(here.y+advect.y+dt*(c2*lap/(dx*dx)-spring*here.x+source)+clamp(impulse,-8.,8.))*decay;
#else
    float spring=3.05*saturate(h*.5);
    float decay=rcp(1.+dt*(.57+.076*length(current)));
    float v=(here.y+advect.y+dt*(c2*lap/(dx*dx)-spring*here.x)+clamp(impulse,-8.,8.))*decay;
#endif
    float cap=min(.76,.32*h);
    float eta=clamp(here.x+advect.x+dt*v,-cap,cap);
    float2 slope=float2(b.x-a.x,d.x-c.x)*(.5/dx);
    if(h<.019){eta=0;v=0;slope=0;}
    state.Store(waveState(cells(),hOut,index),packValues(float2(eta,clamp(v,-9.,9.))));
    state.Store(waveNormal(cells(),index),packValues(slope));
}
#endif

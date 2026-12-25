// Surface links are a different graph from the pressure fluxes. Build
// them only over the active columns, once per rendered simulation frame.
struct WaterPair { WaterSpan river,roof; uint leaving; };
bool faceFilm(float g,float h,uint j){
    return CoatsFace(g,h,ground[j],F(LEVEL,j),pitch);
}
WaterPair readColumn(uint i) {
    WaterPair p;
    p.leaving=state.Load(4*(RETURN*cells()+i));
    const float g=ground[i],stage=F(LEVEL,i);
    p.river.bottom=g;p.river.top=underCeiling(i);p.river.level=stage;
    p.river.depth=min(F(hIn,i),max(0,stage-g));
    uint history=state.Load(4*(SHORE_HISTORY*cells()+i));
    float skin=bankFilm(bankCover(history,false));
    if(skin>p.river.depth&&!floorSolid(i)&&p.river.top>g+skin+.06){
        p.river.depth=skin;
        p.river.level=g+skin;
    }
    // Use only the original stage on both sides. Suppression affects
    // emission of the surface mesh, never the conserved volume or momentum.
    [branch]if(p.river.depth>.002&&p.river.depth<.9*pitch&&(!p.leaving||hasUpper(i))){
        uint x=i%nx;
        float h=p.river.depth;
        if(faceFilm(g,h,x?i-1:i)||faceFilm(g,h,x+1<nx?i+1:i)||
           faceFilm(g,h,i>=nx?i-nx:i)||faceFilm(g,h,i+nx<cells()?i+nx:i))p.river.depth=0;
    }
    const float deck=upperY(i);
    p.roof.bottom=deck;p.roof.top=1.e6;
    p.roof.depth=hasUpper(i)?max(F(OVER+hIn,i),bankFilm(bankCover(history,true))):0;
    p.roof.level=deck+p.roof.depth;
    return p;
}
#if defined(CROWN_FLIP)
// Does the falling surface begin at this side of the column (Drape in
// physics_nappe.hlsl, one step ago)? 0 +x, 1 +z, 2 -x, 3 -z.
bool drapedFrom(uint i,uint side){
    uint key=((i<<2u)|side|0x04000000u)+1u,slot=randomBits(((i<<2u)|side)+1u);
    [loop]for(uint k=0;k<8u;++k){
        uint at4=drapeHead(cells(),(slot+k)&(drapeFaces-1u));
        if(state.Load(at4)==key)return (state.Load(at4+8u)>>31u)!=0u;
    }
    return false;
}
#endif
uint edgeBetween(WaterPair a,WaterPair b,uint i,uint face) {
    uint e=SheetLinks(a.river,a.roof,b.river,b.roof);
    // Only an actual detached discharge can cut a continuous terrain
    // link. Use the same oriented pair for both endpoints. A bridge
    // launch must never cut the lower river beneath it.
    if((e&1u)&&a.roof.bottom<=waterDryLevel&&b.roof.bottom<=waterDryLevel){
        uint axis=face==OVER_X?0u:16u;
#if defined(CROWN_FLIP)
        // AI_NAV_WATER_JOINT. The surface parts only where there is air under what
        // leaps: the sill stands out of the water beyond. Over a drowned one it
        // is a slope, however much of it flies.
        if((((a.leaving>>axis)&255u)&&a.river.bottom>b.river.level)||
           (((b.leaving>>(axis+8u))&255u)&&b.river.bottom>a.river.level))e&=~1u;
        // And where the falling surface has it, all along the edge: half of an
        // edge that ended there and half that sloped down made a step of 3 m.
        float fall=a.river.bottom-b.river.bottom;
        [branch]if((e&1u)&&abs(fall)>pitch&&
            drapedFrom(fall>0?i:i+(axis?nx:1u),(axis?1u:0u)+(fall>0?0u:2u)))e&=~1u;
#else
        uint leaps=(a.leaving>>axis)|(b.leaving>>(axis+8u));
        if(leaps&255u)e&=~1u;
#endif
    }
    if((e&1u)&&sideWall(i,i+(face==OVER_X?1:nx),face==OVER_X))e&=~1u;
    if(e&14u)e=SillLinks(e,a.river,a.roof,b.river,b.roof,sillAt(i,face));
    return e;
}
// Store links relative to the current cell, but test launch bytes in
// canonical (west to east, south to north) order on *both* sides.
uint linksAround(uint i,uint x,uint z,WaterPair p,WaterPair a,WaterPair b,WaterPair c,WaterPair d){
    return (x+1<nx?edgeBetween(p,b,i,OVER_X):0u)|((z+1<nz?edgeBetween(p,d,i,OVER_Z):0u)<<4u)|
        ((x?ReverseLinks(edgeBetween(a,p,i-1,OVER_X)):0u)<<8u)|
        ((z?ReverseLinks(edgeBetween(c,p,i-nx,OVER_Z)):0u)<<12u);
}
// Take one-sided differences near a wall. Pressure head, ground and
// stagnant water on another floor never contribute to the normal.
float2 linkedHeight(WaterPair p,uint e,float fallback) {
    return (e&3u)?float2((e&1u)?p.river.level:p.roof.level,1):float2(fallback,0);
}
// A positive, normalised filter along the linked X/Z lines. The cubic
// B-spline weights are 1:4:1 on a complete row. Where a line ends the
// missing weight stays at the centre. No support/pressure height can
// prop up the result, and no filtered value feeds back into the balance.
void filterSheet(uint i,float stage,WaterPair a,WaterPair b,WaterPair c,WaterPair d,uint e,uint sheet) {
    e>>=2u*sheet;
    float2 l=linkedHeight(a,e>>8u,stage),r=linkedHeight(b,e,stage);
    float2 s=linkedHeight(c,e>>12u,stage),n=linkedHeight(d,e>>4u,stage);
    float2 delta=float2(l.x+r.x,s.x+n.x)-2*stage;
    float filtered=stage+(delta.x+delta.y)*(1./6.);
    float2 slope=float2(r.x-l.x,n.x-s.x)/(pitch*max(1,float2(l.y+r.y,s.y+n.y)));
    S(sheet?VIS_HIGH:VIS_LOW,i,filtered);
    state.Store(4*((sheet?SLOPE_HIGH:SLOPE_LOW)*cells()+i),packValues(clamp(slope,-3.,3.)));
}
// Keep the four discharges separate even on a one-cell wide span.
// These packed values are visual data. Mass and momentum always use
// the full precision limited flux. 1/16 m/s and 1/8 m resolution.
uint outlet(WaterPair p,WaterPair q,uint f,uint axis,uint velocity){
    uint speed=velocity&255u;
    if(!speed)return 0;
    uint bits=0;
    bool deck=p.roof.bottom>waterDryLevel;
    float lip=deck?max(p.roof.bottom,sillAt(f,axis)):p.river.bottom;
    float head=(deck?p.roof.level:p.river.level)-lip;
    float low=q.roof.bottom>waterDryLevel?q.roof.level:q.river.level;
    float drop=lip-low;
    if(drop>0&&head>0){
        bits=speed|(uint(min(255.,round(8*drop)))<<8u);
    }
    return bits;
}
void rim(uint i,uint x,uint z,uint links,WaterPair p,WaterPair a,WaterPair b,WaterPair c,WaterPair d){
    uint e=OpenSides(links,p.roof.bottom>waterDryLevel?1u:0u);
    uint u=0,v=0;
    [branch]if(e){
        uint launch=p.leaving;
        if(x+1<nx&&(e&1u))u|=outlet(p,b,i,OVER_X,launch);
        if(x&&(e&4u))u|=outlet(p,a,i-1,OVER_X,launch>>8u)<<16u;
        if(z+1<nz&&(e&2u))v|=outlet(p,d,i,OVER_Z,launch>>16u);
        if(z&&(e&8u))v|=outlet(p,c,i-nx,OVER_Z,launch>>24u)<<16u;
    }
    state.Store(4*(RIM_X*cells()+i),u);
    state.Store(4*(RIM_Z*cells()+i),v);
}
[numthreads(8,8,1)]
void Reconstruct(uint3 id:SV_DispatchThreadID){
    uint x,z;
    if(!cell(id.xy,x,z))return;
    if(id.x+id.y==0){
        uint base=dropBase(cells(),hIn);
        state.Store(base+4,min(dropsMax,state.Load(base+4)));
        base=fallBase(cells(),hIn);
        state.Store(base+4,min(fallsMax,state.Load(base+4)));
    }
    uint i=at(x,z);
    WaterPair p=readColumn(i);
    uint offset=4*(SHEET_LINKS*cells()+i);
    bool wet=WetSpan(p.river),over=WetSpan(p.roof);
    uint coated=wet?0u:0x10000u;
    if(!wet&&!over){state.Store(offset,coated);return;}
    WaterPair a=readColumn(x?i-1:i),b=readColumn(x+1<nx?i+1:i);
    WaterPair c=readColumn(z?i-nx:i),d=readColumn(z+1<nz?i+nx:i);
    uint e=linksAround(i,x,z,p,a,b,c,d);
    bool cascade=wet&&p.roof.bottom<=waterDryLevel&&p.leaving!=0u;
    state.Store(offset,e|coated|(cascade?0x20000u:0u));
    if(wet)filterSheet(i,p.river.level,a,b,c,d,e,0);
    if(over||cascade)rim(i,x,z,e,p,a,b,c,d);
    if(over)filterSheet(i,p.roof.level,a,b,c,d,e,1);
}

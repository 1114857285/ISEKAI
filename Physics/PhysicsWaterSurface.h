// Shared CPU / HLSL contract, in metres. The hydraulic edge and the
// visible free surface have different tests. A perched puddle can drain
// into a stream without being a connected piece of its surface.
#ifdef __cplusplus
#pragma once
#include <cmath>
#include <cstdint>
namespace Phys::WaterSurface {
using uint=std::uint32_t;
#define WATER_INLINE inline constexpr
#else
#define WATER_INLINE
#endif
struct WaterSpan {
    float bottom,top,level,depth;
};
WATER_INLINE bool WetSpan(WaterSpan a){return a.depth>.002f;}
// A partly drained cliff face is a wetted boundary, not a vertex
// from which a deep neighbouring pool may hang. A continuous sloping
// sheet (depths of the same order) and a submerged bed remain linked.
WATER_INLINE bool CoatsFace(float highBed,float h,float nearBed,float nearLevel,float spacing){
    float exposed=highBed-nearLevel;
    return exposed>1.1f*spacing&&highBed-nearBed>1.6f*spacing
        &&h>0.f&&h<.32f*exposed&&nearLevel-nearBed>2.f*h;
}
// The ground is the engine's continuous triangle height field. Even a
// steep ramp has a bed at the midpoint. Unlink a natural brink only when
// the solver actually launches water there (see physics_water_surface).
// A slope-only test produces one false waterfall per row on a steep plane.
WATER_INLINE bool SurfaceLink(WaterSpan a,WaterSpan b,bool aSolid,bool bSolid) {
    return WetSpan(a)&&WetSpan(b)&&a.level<=b.top+.001f&&b.level<=a.top+.001f
        &&(!aSolid||a.bottom<=b.level+.001f)&&(!bSolid||b.bottom<=a.level+.001f);
}
WATER_INLINE bool UnsupportedLip(float bottom,float otherBottom,float otherLevel,bool solid,float pitch) {
    return solid&&bottom-otherBottom>pitch*(2.f/3.f)&&bottom>otherLevel+.001f;
}
// Each end has two possible sheets, indexed lower=0 and upper=1. The
// bit matrix is stored as two row masks in 0..1 and 2..3. Dry nodes
// have no incident edge, including at a diagonal-only contact.
WATER_INLINE uint SheetLinks(WaterSpan loA,WaterSpan hiA,WaterSpan loB,WaterSpan hiB){
    return (SurfaceLink(loA,loB,false,false)?1u:0u)
        |(SurfaceLink(loA,hiB,false,true)?2u:0u)
        |(SurfaceLink(hiA,loB,true,false)?4u:0u)
        |(SurfaceLink(hiA,hiB,true,true)?8u:0u);
}
// A narrow transverse obstacle is a crest on a shared face, not a
// support across a whole storage cell. The river can pass underneath.
WATER_INLINE uint SillLinks(uint links, WaterSpan a,WaterSpan ah,WaterSpan b,WaterSpan bh,float sill){
    if(a.level+.001f<sill||bh.level+.001f<sill)links&=~2u;
    if(ah.level+.001f<sill||b.level+.001f<sill)links&=~4u;
    if(ah.level+.001f<sill||bh.level+.001f<sill)links&=~8u;
    return links;
}
WATER_INLINE uint ReverseLinks(uint e){return (e&9u)|((e&2u)<<1u)|((e&4u)>>1u);}
// East, north, west, south. Each direction has two possible receivers.
// An upper surface can join an open stream even as the underside ends.
WATER_INLINE uint OpenSides(uint links,uint layer){
    uint rows=links>>(2u*layer);
    uint gaps=~(rows|(rows>>1u))&0x1111u;
    return (gaps&1u)|((gaps>>3u)&2u)|((gaps>>6u)&4u)|((gaps>>9u)&8u);
}
WATER_INLINE uint NextSheets(uint sheets,uint edge){
    return ((sheets&1u)!=0u?(edge&3u):0u)|((sheets&2u)!=0u?(edge>>2u):0u);
}
// A square of four neighbouring columns. a -- b
// Only cardinal edges may connect them.     |    |
//                                           c -- d
// Each of the 4 columns has at most two layers. The same corner is
// evaluated in canonical order from every incident wet patch.
WATER_INLINE uint ConnectedSheets(uint seed,uint ab,uint ac,uint bd,uint cd) {
    uint set=seed;
    for(uint j=0u;j<7u;++j){
        uint a=set&3u,b=(set>>2u)&3u,c=(set>>4u)&3u,d=set>>6u;
        uint next=set|NextSheets(b,ReverseLinks(ab))|NextSheets(c,ReverseLinks(ac))
            |((NextSheets(a,ab)|NextSheets(d,ReverseLinks(bd)))<<2u)
            |((NextSheets(a,ac)|NextSheets(d,ReverseLinks(cd)))<<4u)
            |((NextSheets(b,bd)|NextSheets(c,cd))<<6u);
        if(next==set)break;
        set=next;
    }
    return set;
}
#undef WATER_INLINE
#ifdef __cplusplus
} // namespace Phys::WaterSurface
#endif

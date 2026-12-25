// Shared by the GPU projection and the platform-independent geometry tests.
// Four by four horizontal probes cover one shallow-water control volume.
// No asset identifiers or assumed world coordinates are involved.
#ifdef __cplusplus
#pragma once
#include <cstdint>
namespace Phys::WaterColumn {
using uint = std::uint32_t;
#define COLUMN_PURE inline constexpr
#else
#define COLUMN_PURE
#endif
COLUMN_PURE bool WidePatch(uint mask) {
    // At least 2 by 2 adjacent samples. 0x777 masks the rightmost column
    // and the last row, so bits on two rows never wrap into a fake patch.
    uint pairBits=mask&(mask>>1u);
    return (pairBits&(pairBits>>4u)&0x777u)!=0u;
}
COLUMN_PURE bool Sealed(uint contact) {
    // A wall crossing a cell also closes it when the wall is thin.
    uint pairs=contact&(contact>>4u);
    uint across=pairs&(pairs>>8u);
    uint horizontal=contact&(contact>>1u);
    uint along=horizontal&(horizontal>>2u);
    return (across&0xfu)!=0u || (along&0x1111u)!=0u || !WidePatch(~contact&0xffffu);
}
// A covered reach can have load-bearing side walls. Classify a
// straight path only when two adjacent interior lanes stay empty all
// the way between opposite faces. A one-lane slit remains sealed.
// 1 = X passage, 2 = Z passage. No turn through the side walls.
COLUMN_PURE uint Passage(uint contact) {
    uint cols=(contact|(contact>>4u)|(contact>>8u)|(contact>>12u))&15u;
    uint rows=(contact|(contact>>1u)|(contact>>2u)|(contact>>3u))&0x1111u;
    bool x=(rows&0x0110u)==0u&&(rows&0x1001u)==0x1001u;
    bool z=(cols&6u)==0u&&(cols&9u)==9u;
    return x&&!z?1u:z&&!x?2u:0u;
}
COLUMN_PURE bool CrossesSide(uint axis,bool alongX){
    return (axis&(alongX?2u:1u))!=0u;
}
COLUMN_PURE uint RectMask(uint x0,uint z0,uint x1,uint z1) {
    uint row=((2u<<x1)-1u)&~((1u<<x0)-1u);
    uint rows=((2u<<z1)-1u)&~((1u<<z0)-1u);
    return row*((rows&1u)|((rows&2u)<<3u)|((rows&4u)<<6u)|((rows&8u)<<9u));
}
// Every actual barrier has a crest. A narrow beam off the ground needs
// a broad patch to carry a layer, a sealed wall can always be overtopped.
COLUMN_PURE bool CarriesUpper(uint occupied,uint contact) {
    return WidePatch(occupied)||Sealed(contact);
}
#undef COLUMN_PURE
#ifdef __cplusplus
} // namespace Phys::WaterColumn
#endif

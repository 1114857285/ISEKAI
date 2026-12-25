#pragma once
// AI_NAV_CROWN_SOIL_FLUX. Exact early outs for the original height samples.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace Phys::SoilRelief {

// Each rounded ray from (gx,gz) is monotone in both grid axes. Its samples
// therefore lie in nested rectangles from the rounded source to the target.
// Across each rectangle carry the lowest height and an upper bound for every
// possible later rise. A steep descent alone does not mark a path blocked.
// The bound proves a clear path only. Ambiguous paths still use the actual
// DDA so a neighbouring building or ridge cannot block the wrong ray.
class Paths {
    struct Bound {float low,rise;};
    std::vector<Bound> bounds;
    const float* heights;
    int stride,firstX,firstZ,width;
    float gx,gz,source;
    std::size_t Index(int x,int z)const{
        return std::size_t(z-firstZ)*width+(x-firstX);
    }
public:
    // Coordinates of the source and the inclusive target rectangle are
    // already clamped to the height map by the caller.
    Paths(const float* h,int nx,float x0,float z0,int left,int top,int right,int bottom)
        :heights(h),stride(nx),gx(x0),gz(z0){
        const int cx=int(gx+.5f),cz=int(gz+.5f);
        firstX=std::min(left,cx);firstZ=std::min(top,cz);
        right=std::max(right,cx);bottom=std::max(bottom,cz);
        width=right-firstX+1;
        source=h[cx+cz*nx];
        bounds.resize(std::size_t(width)*(bottom-firstZ+1));
        auto row=[&](int z,int dz){
            auto extend=[&](int x,int dx){
                const float y=h[x+z*nx];
                Bound r{y,0};
                if(dx)r=bounds[Index(x-dx,z)];
                if(dz){
                    const Bound prev=bounds[Index(x,z-dz)];
                    r.low=std::min(r.low,prev.low);
                    r.rise=std::max(r.rise,prev.rise);
                }
                r.rise=std::max(r.rise,y-r.low);
                r.low=std::min(r.low,y);
                bounds[Index(x,z)]=r;
            };
            extend(cx,0);
            for(int x=cx+1;x<=right;++x)extend(x,1);
            for(int x=cx-1;x>=firstX;--x)extend(x,-1);
        };
        row(cz,0);
        for(int z=cz+1;z<=bottom;++z)row(z,1);
        for(int z=cz-1;z>=firstZ;--z)row(z,-1);
    }
    // Only the caller's smoothstep interval matters. Return a saturated
    // endpoint where the exact climb cannot change that smoothstep.
    float Climb(int x,int z,float clear,float blocked)const{
        if(bounds[Index(x,z)].rise<=clear)return 0;
        if(heights[x+z*stride]-source>=blocked)return blocked;
        float low=source,climb=0;
        const int segments=std::max(1,int(std::ceil(std::max(std::abs(x-gx),std::abs(z-gz)))));
        const float sx=(x-gx)/segments,sz=(z-gz)/segments;
        for(int k=1;k<=segments;++k){
            const float y=heights[int(gx+sx*k+.5f)+stride*int(gz+sz*k+.5f)];
            climb=std::max(climb,y-low);low=std::min(low,y);
            if(climb>=blocked)return blocked;
        }
        return climb;
    }
};

// The 5 x 5 stencil has only six squared distances. Test increasing rings,
// checking only bit 1 (a road can be buried). Ten is outside the ramp.
inline int FootingDistance2(const unsigned char* p,int n){
    if(*p&2u)return 0;
    if((p[-1]|p[1]|p[-n]|p[n])&2u)return 1;
    if((p[-n-1]|p[-n+1]|p[n-1]|p[n+1])&2u)return 2;
    if((p[-2]|p[2]|p[-2*n]|p[2*n])&2u)return 4;
    if((p[-n-2]|p[-n+2]|p[n-2]|p[n+2]|p[-2*n-1]|p[-2*n+1]|p[2*n-1]|p[2*n+1])&2u)return 5;
    return ((p[-2*n-2]|p[-2*n+2]|p[2*n-2]|p[2*n+2])&2u)?8:10;
}
} // namespace Phys::SoilRelief

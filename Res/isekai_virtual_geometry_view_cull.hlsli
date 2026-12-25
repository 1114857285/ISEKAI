#ifndef ISEKAI_IVG_VIEW_CULL_INCLUDED
#define ISEKAI_IVG_VIEW_CULL_INCLUDED

// GPU transient node flags 0..8 are owned by selection. The next ten encode
// conservative coverage for the camera and up to four sun cascades.
static const uint IvgViewBits=31u,IvgPossibleShift=9u,IvgInsideShift=14u;
static const float IvgCommandCullSlack=0.0000225;
uint IvgPossibleViews(uint flags) { return (flags>>IvgPossibleShift)&IvgViewBits; }
uint IvgInsideViews(uint flags) { return (flags>>IvgInsideShift)&IvgViewBits; }

bool IvgOutsideSide(float4 plane,float4 roundoff,float3 lo,float3 hi,float4 extent,float slack) {
    const float support=dot(plane.xyz,lerp(lo,hi,step(0,plane.xyz)))+plane.w;
    const float guard=(dot(roundoff,extent)+1.0)*slack;
    return isfinite(support)&&isfinite(guard)&&support < -guard;
}
#endif

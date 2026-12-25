// Shared by the ground renderer, suspended sediment and the water solver.
// Paving stays in [0,1]. The next interval starts at 2, before interpolation.
#ifdef __cplusplus
#pragma once
#include <cmath>
namespace Phys::Water::Bed {
using std::floor;
using uint=unsigned;
#define BED_FN inline
inline float Encode(float paving,unsigned code){return paving+2.f*float(code);}
#else
#define BED_FN
#endif
BED_FN float BedLayer(float value){return floor(.5f*value);}
BED_FN float BedPaving(float value){return value-2.f*BedLayer(value);}

// Common random numbers for translated, repeatable experiments. Use
// only for sampling. Cell addresses, cohort IDs and trajectories stay
// independent. Ordinary worlds use the unmodified cell index.
BED_FN uint SampleCell(uint index,uint x,uint period){
#ifndef __cplusplus
    [branch]
#endif
    if(period==0u)return index;
    return index-(x/period)*period;
}

// Both losses model the same city drainage system. Zero capacity seals
// the bed, including the depth-proportional term in deep water.
BED_FN float WaterDrainage(float h,float capacity,float seconds){
    return capacity>0.f?seconds*(capacity+.01f*h):0.f;
}
#undef BED_FN
#ifdef __cplusplus
}
#endif

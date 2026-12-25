#pragma once
#include "CrownPlan.h"

namespace CrownCity {
struct Matter;
inline constexpr U companySize=50, companyCount=20;
static_assert(companySize==50&&companyCount*companySize==1000);
struct Perch {
    V foot;
    U tile;
};
// Call on the intact Matter and its original Plan. The tile index stays
// valid for the life of the map, including Restore() between rounds.
bool PlaceArchers(const Matter&,const Plan&,V player,std::vector<Perch>& positions);
} // namespace CrownCity

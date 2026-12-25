// AI_NAV_CROWN_DISTRICTS. Same city, long-range ridge and cuttable valley.
// Source comparison and scale checks in Docs/IsekaiSandbox/CrownCity/VALLEY_CN.md.
#include "CrownPlan.h"
#include "CrownLab.h"
#include <array>
#include <functional>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace CrownCity {
#include "CrownBasins.inl"
#include "CrownSpires.inl"
#include "CrownGarden.inl"
#include "CrownCrossings.inl"
#include "CrownCivic.inl"
#include "CrownDistricts.inl"
#include "CrownRocks.inl"
#include "CrownPile.inl"
#include "CrownPavilion.inl"
#include "CrownCabin.inl"
#include "CrownFrontier.inl"
#include "CrownLabPlan.inl"

bool OnFrontier(){
    static const bool on=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_FRONTIER",false);
    return on;
}
Plan MakePlan() {
    if(OnFrontier())return Frontier::Make();
    Plan p;
    p.masses.reserve(39500);p.detail.reserve(187000);
    Basin::Ground(p);
    Temple::Acropolis(p);
    Temple::Fortifications(p);
    Palace(p,{-470,Basin::west,160},1.f,false);
    Palace(p,{505,Basin::east,18},.855f,true);
    Districts::Seat(p);
    Districts::Habitat(p);
    Districts::Hills(p);
    if(Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_PEAK",true))Ranges(p);
    float top=0;
    U houses=0,cliffs=0,palaces=0,crowns=0;
    std::array<U,4> ranks{};
    for(const auto& s:p.sites){
        ++ranks[U(s.gilding)];
        houses+=U(s.use==Use::House);cliffs+=U(s.use==Use::Rock);
        palaces+=U(s.use==Use::Hall);crowns+=U(s.use==Use::Crown);
    }
    std::printf("[Gilding] residential=%u civic=%u royal=%u natural=%u\n",ranks[1],ranks[2],ranks[3],ranks[0]);
    for(const auto& m:p.masses)top=std::max(top,m.shape.hi.y);
    std::printf("[Valley] width=%.1f height=%.1f houses=%u crags=%u halls=%u crowns=%u masses=%zu finish=%zu\n",
        (p.terrain.nx-1)*p.terrain.pitch,top,houses,cliffs,palaces,crowns,p.masses.size(),p.detail.size());
    return p;
}
} // namespace CrownCity

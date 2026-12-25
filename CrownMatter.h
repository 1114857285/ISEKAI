#pragma once
#include "CrownPlan.h"
#include "FractureSkin.h"
#include "CrownGround.h"
namespace CrownCity {
struct Loss {
    U cells=0,sites=0,crowns=0;
    float volume=0;
};
struct Matter {
    struct Structure {
        Use use;
        U total=0,left=0,apex=0,topLeft=0;
        U seated64=0; // original contacting area, in 1/64 m2 increments
        float peak=-1.e6f,base=1.e6f;
        bool fallen=false;
    };
    struct Collision {
        Fracture::Brick volume;
        std::vector<Box> solids;
        U structure;
        bool summit;
        bool timber=false,bedrock=false;
    };
    std::vector<Structure> structures;
    std::vector<Collision> contact;
    // `leaf`: its instances in the skin, as they were built; `left`: what fire
    // has left of it (AI_NAV_CROWN_ELEMENTS_TREES).
    struct Bough { V centre,pin; float radius; std::vector<std::pair<U,Fracture::Facing>> leaf; mutable float left=1; };
    // The tree under it, for how it bends (AI_NAV_PHYSICS_BEND): the tile of the
    // stem, its foot, its width there, and the bark on both, as built.
    struct Canopy { U tile; V centre; float radius; std::vector<Bough> lobes;
                    U stem=~0u; V foot{}; float clear=0,wood=0,peak=0; Fracture::Finish finish[2]; std::vector<std::pair<U,Fracture::Facing>> bark; };
    std::vector<Canopy> trees;
    bool Alone(U tree) const {      // nothing but its stem and its crown in that structure
        if(tree>=trees.size()||trees[tree].stem==~0u)return false;
        const auto& a=contact[trees[tree].stem];const auto& b=contact[trees[tree].tile];
        return structures[a.structure].total==a.volume.Size()+b.volume.Size();
    }
    struct Footing { V at; U tile; bool bearing,initial; };
    std::vector<Footing> footings;
    Soil land;
    std::vector<U> cells;
    float capacity=0;
    Loss destroyed{};
    bool Build(const Plan& plan,Fracture::Topology& t,Fracture::Skin& surface);
    bool Apply(const Fracture::Publication& delta,Loss& frame);
    bool Resolve(const std::vector<U>& departures,Loss& frame);
    void Restore();
    Hit Trace(V from,V unit,float distance,V half={},bool surface=false,bool foliage=true) const;
    Hit CrushContact(V centre,V half,float overhang) const;
    bool Obstructed(V point) const;
    float ClearHeight(V foot,V half) const;
    bool LostBearing(Soil::Rect changed,std::vector<U>& sites);
};
} // namespace CrownCity

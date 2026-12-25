#pragma once
// AI_NAV_CROWN_PLAN: author in metres, gravity -Y, south approach looking +Z.
// Bodies are structural solids, not hitpoints. A facing is attached to one
// point on a solid. It falls with that point and cannot support an upper floor.
#include "FractureTopology.h"
#include "Physics/PhysicsErosion.h"

namespace CrownCity {
using Fracture::V;
using Fracture::Box;
using U=std::uint32_t;
enum class Use:U { Curtain, Bastion, House, Hall, Spire, Crown, Garden, Span, Rock };
enum class Gilding:U { None=0, Residence=1, Civic=2, Royal=3 };
constexpr Gilding GradeOf(Use use){
    switch(use){
    case Use::Rock:case Use::Garden:return Gilding::None;
    case Use::House:return Gilding::Residence;
    case Use::Crown:return Gilding::Royal;
    default:return Gilding::Civic;
    }
}
struct Material {
    V rgb;
    float metal=0.f;
    float rough=.79f;
    float stone=1.f;
    // Effective bulk density of the load-bearing material, in tonnes/m³.
    // Gilding and window colour do not set the mass of an entire wall.
    float density=2.42f;
};
struct Site {
    Use use;
    V centre;
    Gilding gilding;
};
struct Mass {
    Box shape;
    Material material;
    float pitch;
    U site;
};
struct Finish {
    V centre,size;
    Material material;
    V angles;     // radians, X Y Z, DirectX RollPitchYaw convention
    U host;
    V pin;
    // Local differential of a radial sector, evaluated after destruction
    // in the same object frame as its host. Zero for a planar facing.
    V profile{};
};
struct Plan {
    Fracture::Heightfield terrain;
    // Strength at each grid vertex of the original street and court paving.
    std::vector<float> paving;
    std::vector<Phys::Erosion::Layer> layers;
    std::vector<Site> sites;
    std::vector<Mass> masses;
    std::vector<Finish> detail;
    struct Peak {Box box;U site;};              // mountains of blocks (CrownPile.inl)
    std::vector<Peak> peaks;
    U SiteAt(Use use,V centre,Gilding gilding) {
        sites.push_back({use,centre,gilding});
        return U(sites.size()-1);
    }
    U SiteAt(Use use,V centre){return SiteAt(use,centre,GradeOf(use));}
    U Add(U site,V centre,V size,Material m,float pitch=1.24f) {
        masses.push_back({{centre-size*.5f,centre+size*.5f},m,pitch,site});
        return U(masses.size()-1);
    }
    void Trim(U host,V centre,V size,Material m,V angles={}) {
        auto b=masses[host].shape;
        detail.push_back({centre,size,m,angles,host,Fracture::Max(b.lo,Fracture::Min(centre,b.hi))});
    }
    // Y-axis section of a turned shell. Base is the ring axis at the lower
    // edge. Each segment attaches to a distinct point of the bearing mass.
    void Ring(U host,V base,float yExtent,float bottom,float top,float wall,Material m,int sides=16) {
        constexpr float pi=3.141592654f;
        const float half=pi/sides,c=std::cos(half),s=std::sin(half);
        wall=std::min(wall,.97f*std::min(bottom,top));
        const float mid=.5f*(bottom+top-wall);
        for(int j=0;j<sides;++j){
            const float angle=(2*j+1)*half;
            const V r{std::sin(angle),0,std::cos(angle)};
            Trim(host,base+V{0,yExtent*.5f,0}+r*(c*mid),{2*s*mid,yExtent,wall*c},m,{0,angle,0});
            detail.back().profile={(top-bottom)/mid,wall/mid,(top-bottom)/wall};
        }
    }
};
// Door side: 0=-Z, 1=+X, 2=+Z, 3=-X. Plot width along facade.
void Dwelling(Plan& plan,V base,float width,float depth,int doorSide,U seed,bool copper);
Plan MakePlan();
// AI_NAV_CROWN_FRONTIER: a holding on the continent of Terava in the place of the city.
bool OnFrontier();
std::vector<Fracture::V> FrontierMarks(unsigned what);    // where the holding has 0 its trees, 1 its stones; x and z
inline const Fracture::V yardAt{-23,0,-3};            // where the wares of the holding lie; the way in is from -Z
constexpr float frontierBoard=6;           // z of its notice board, x is 0; it faces -Z
} // namespace CrownCity

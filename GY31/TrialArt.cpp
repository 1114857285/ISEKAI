#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Costume.h"
#include "Trial.h"
#include "TrialArt.h"
#include <unordered_map>
#include <utility>

namespace isekai::trial {
using namespace dawn;
namespace wear = dawn::wardrobe;
namespace {
constexpr auto first = unsigned(PrimitiveMeshKind::TrialHelm);
static_assert(first + wear::Count == unsigned(PrimitiveMeshKind::TrialValley));
static_assert(unsigned(PrimitiveMeshKind::TrialBracer)==first+wear::Bracer);

// These authored, untextured meshes use their unused tangent stream for RGB
// and a dye chart. A normal-mapped mesh always has a handedness of +/- 1.
// Chart 0 is painted metal; 1 unit fabric, 2 edging, 3 turf, 4 pennants,
// 5 gate hangings. The vertex shader restores conventional surface channels.
void appendMesh(PrimitiveMeshData& mesh,const Geometry& source,bool costume){
    auto& vertices=mesh.vertices;
    vertices.reserve(source.vertices.size());
    for(auto& v:source.vertices) {
        float chart=costume?v.extra.x:0.f;
        auto ink=v.color;
        if(!costume) {
            if(v.extra.x==1)chart=3;
            if(v.extra.x==3) {
                chart=4;
                ink=v.extra.z>.5f?V4{.84f,.16f,.16f,1}:V4{.12f,.36f,.71f,1};
            }
            if(v.extra.x==11)chart=5;
        }
        vertices.push_back({v.pos,v.normal,{ink.x*ink.x,ink.y*ink.y,ink.z*ink.z,-4.f-chart},v.uv});
    }
    mesh.indices=source.indices;
}
}

PrimitiveMeshData makeMesh(PrimitiveMeshKind kind) {
    PrimitiveMeshData mesh;
    if(kind<PrimitiveMeshKind::TrialValley){
        wear::Tailor tailor;
        tailor.make(wear::Style(unsigned(kind)-first));
        appendMesh(mesh,tailor,true);
        return mesh;
    }
    Forms forms;
    Seed seed;
    if(kind==PrimitiveMeshKind::TrialCityRidge) {
        forms.horizon(seed,true);
        forms.siegeDress(seed);
    } else forms.valley();
    appendMesh(mesh,forms,false);
    return mesh;
}

void dress(std::vector<PrimitiveDirectInstanceDesc>& parts,const std::vector<ArmorySlot>& roster,
           const V3& eye,const V3& anchor,const V3& player){
    const bool city=siege();
    // Only the static art of the set. Existing physical geometry, live gates,
    // stairs, ladders, projectiles and simulation-owned rubble keep ownership.
    PrimitiveDirectInstanceDesc landscape{};
    landscape.kind=city?PrimitiveMeshKind::TrialCityRidge:PrimitiveMeshKind::TrialValley;
    landscape.world._41=anchor.x;
    // Sole visible floor; match the physics plane in AddEncounterTestMapScene.
    if(!city)landscape.world._42=.02f+.08f*.5f-.021f;
    landscape.world._43=anchor.z;
    parts.push_back(landscape);
    // Match by live entity id, never by render order or a recorded actor id.
    static std::unordered_map<unsigned,ArmorySlot> actors;
    actors.clear();
    actors.reserve(roster.size());
    // Resolve the short sightline once per friendly actor, not per body part.
    // One coverage value controls the whole silhouette in the main view only.
    const V3 ray=player+V3{0,1.15f,0}-eye;
    const float groundSpan=ray.x*ray.x+ray.z*ray.z;
    const bool allySecond=choice==Match::Defend;
    for(auto slot:roster){
        if(choice==Match::Trio){
            if(!slot.second)continue; // The named companions wear their own skinned outfits.
            // The authored trio roster orders Copperback before the two swordsmen.
            // Retain his identity if one of the fighters falls out of the active list.
            static const unsigned captain=slot.actor;
            slot.role=slot.actor==captain?7u:0u;
        }
        if(slot.second==allySecond && groundSpan>.01f){
            const V3 d=slot.feet-eye;
            const float t=(d.x*ray.x+d.z*ray.z)/groundSpan;
            if(t>-.09f&&t<1.f) {
                const V3 delta=d-ray*t;
                if(delta.y<.18f&&delta.y>-2.2f)
                    slot.coverage=gate(.31f,.93f,sqrtf(delta.x*delta.x+delta.z*delta.z));
            }
        }
        actors.emplace(slot.actor,slot);
    }
    const size_t original=parts.size();
    parts.reserve(original + 6*actors.size());
    for(size_t i=0;i<original;++i) {
        auto& bone=parts[i];
        if(!bone.entityId)continue;
        auto it=actors.find(bone.entityId);
        if(it==actors.end())continue;
        const auto& slot=it->second;
        if(slot.coverage<1)bone.color.w=-1-slot.coverage;
        if(bone.partId>10&&bone.partId!=61&&bone.partId!=62)continue;
        const auto& m=bone.world;
        const float dx=m._41-eye.x,dy=m._42-eye.y,dz=m._43-eye.z;
        const float dist2=dx*dx+dy*dy+dz*dz;
        auto id=wear::extra(bone.partId,slot.role,bone.entityId);
        if(!id)continue;
        auto style=wear::Style(id-wear::Base);
        if(style==wear::Mantle && std::abs(m._22)<.35f)style=wear::Collar;
        // Nearby: all armour. Distant silhouettes keep headgear; tiny metal
        // parts disappear before the body does, not vice versa.
        if(style>=wear::Shoulder && dist2>45*45)continue;
        if(style==wear::Collar && dist2>85*85)continue;
        auto piece=bone;
        piece.kind=PrimitiveMeshKind(first+style);
        piece.partId=0x7000u+bone.partId;
        piece.materialFlags=0;
        const bool b=slot.second;
        auto dye=city?(b?V4{.047f,.125f,.322f,1}:V4{.57f,.198f,.025f,1})
                     :(b?V4{.622f,.024f,.032f,1}:V4{.023f,.175f,.369f,1});
        auto mix=[&](V3 x,float f) {
            dye.x+=(x.x-dye.x)*f;dye.y+=(x.y-dye.y)*f;dye.z+=(x.z-dye.z)*f;
        };
        if(slot.role==8||slot.role==6)mix({.28f,.039f,.45f},.65f);
        if(slot.role==9)mix({0,.355f,.185f},.5f);
        if(slot.role==10)dye={.45f,.62f,.53f,1};
        if(choice==Match::Trio)dye=slot.role==7?V4{.048f,.061f,.118f,1}:V4{.32f,.05f,.035f,1};
        piece.color=dye;
        piece.color.w=bone.color.w;
        piece.surfaceStain=b?V4{1,.055f,.015f,0}:V4{.025f,.66f,1,0};
        if(choice==Match::Trio)piece.surfaceStain=V4{.85f,.37f,.075f,0};
        piece.roughness=.43f;
        piece.metallic=.23f;
        parts.push_back(piece);
    }
}
}

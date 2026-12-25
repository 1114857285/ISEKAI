#pragma once

#include "BattlefieldVoxelLocalTransform.h"
#include "CombatWeaponGeometry.h"
#include "CubeMeshSwordGrip.h"
#include "CultureCharacterMesh.h"

// Far presentation only. A single rigid arm is already cheaper than a
// sampled rig; let its sleeve, hand and gear share that exact frame.
namespace isekai::culture::distant {
using namespace DirectX;
struct Arm {
    XMFLOAT3 center, rotation;
    float length;
    XMMATRIX Parent(float scale,FXMMATRIX root) const noexcept {
        return BattlefieldVoxelLocalTransform::Compose({1,1,1},rotation,
            {center.x*scale,center.y*scale,center.z*scale})*root;
    }
    XMMATRIX Palm(float scale,FXMMATRIX arm) const noexcept {
        return XMMatrixTranslation(0.f,-.5f*length*scale,0.f)*arm;
    }
};
inline constexpr XMFLOAT3 kPalmDimensions{.166f,2.f*CubeMesh::kSwordGripHalfHandY,.164f};

enum class Mount { RightPalm, LeftPalm, BowPalm, ShieldPalm, Back };
inline XMMATRIX Attachment(Mount mount,FXMMATRIX right,CXMMATRIX left,CXMMATRIX back) noexcept {
    switch (mount) {
    case Mount::RightPalm: return XMMatrixRotationX(.96f)*right;
    case Mount::LeftPalm: return XMMatrixRotationX(.82f)*left;
    case Mount::BowPalm: return XMMatrixRotationX(-.76f)*left;
    case Mount::ShieldPalm: return left;
    default: return back;
    }
}
enum class Finish { Primary, Relic, Grip, Metal, Shield };
struct Part {
    uint32_t id;
    Mount mount;
    Finish finish;
    XMFLOAT3 center,size,rotation;
};
template<class Emit>
void Equipment(uint32_t mask,Emit emit) {
    const auto part=[&](uint32_t id,Mount mount,Finish finish,XMFLOAT3 center,XMFLOAT3 size,XMFLOAT3 rotation={}) {
        emit(Part{id,mount,finish,center,size,rotation});
    };
    const auto right=Mount::RightPalm, left=Mount::LeftPalm;
    const auto primary=Finish::Primary, metal=Finish::Metal, grip=Finish::Grip;
    // Use existing blade envelope and hilt, with the center of the handle
    // originating in the palm. Nobody reads these parts to determine hits.
    const auto sword=[&](unsigned first,Mount mount,const CombatWeaponBladeGeometry& blade,
        float hiltCenter,float hiltLength,float hiltWidth,float guardSpan,Finish finish) {
        const auto low=blade.Base(),high=blade.Tip();
        const float guard=low.y-hiltCenter;
        const float bottom=-.5f*hiltLength,top=(std::max)(.5f*hiltLength,guard);
        part(first,mount,grip,{0.f,.5f*(top+bottom),0.f},{hiltWidth,top-bottom,hiltWidth});
        part(first+1,mount,metal,{0.f,guard,0.f},{guardSpan,.10f,hiltWidth});
        part(first+2,mount,finish,{.5f*(low.x+high.x),.5f*(low.y+high.y)-hiltCenter,0.f},
            {(std::max)(blade.lowerSize.x,blade.upperSize.x),high.y-low.y,blade.lowerSize.z});
    };
    const auto staffParts=[&] {
        const auto staff=CombatStaffModelGeometry(mask);
        const auto y=staff.emissionCenter.y;
        part(7,right,grip,{0.f,.5f*(y-.58f),0.f},{.10f,y+.58f,.10f});
        part(8,right,metal,{0.f,y,0.f},{.34f,.11f,.10f},{0.f,0.f,.52f});
        part(9,right,metal,{0.f,y,0.f},{.34f,.11f,.10f},{0.f,0.f,-.52f});
    };
    if (mask&(0x40u|0x80u)) {
        staffParts();
        part(155u,Mount::Back,Finish::Shield,{0.f,0.f,-.04f},{.48f,.52f,.16f});
    } else if (mask&kCombatHandAxe) {
        const auto& edge=CombatAxeEdgeGeometry();
        constexpr float handleCenter=.33f;
        part(7,right,grip,{},{.12f,1.09f,.12f});
        part(8,right,primary,{edge.upperCenter.x,edge.upperCenter.y-handleCenter,0.f},
            {edge.upperSize.x,edge.Tip().y-(edge.lowerCenter.y-.5f*edge.lowerSize.y),edge.upperSize.z});
    } else if (mask&(0x400u|0x800u|0x1000u|0x2000u)) {
        sword(118,right,CombatRelicBladeGeometry((mask&0x2000u)!=0u),-.12f,.46f,.16f,.68f,Finish::Relic);
    } else if (mask&0x10u) {
        const auto& h=CombatGreatSwordHandleGeometry();
        sword(7,right,CombatGreatSwordBladeGeometry(),h.center.y,h.size.y,h.size.x,.68f,primary);
    } else if (mask&0x8u) {
        staffParts();
    } else if (mask&(0x4u|0x20u)) {
        const float size=CombatBowModelScale(mask,false);
        part(9,Mount::BowPalm,grip,{},{.10f,.28f*size,.10f});
        // Limb roots meet the same handle, not separate character-space props.
        for (const float sign:{1.f,-1.f})
            part(sign>0 ? 7u : 8u,Mount::BowPalm,primary,{-.12f*size,sign*.39f*size,0.f},
                {.11f,.80f*size,.10f},{0.f,0.f,sign*.30f});
    } else if (mask&0x100u) {
        sword(7,right,CombatDaggerBladeGeometry(1.f),-.06f,.26f,.10f,.31f,primary);
        sword(10,left,CombatDaggerBladeGeometry(.91f),-.06f,.26f,.10f,.29f,primary);
    } else if (mask&0x1u) {
        const auto& h=CubeMesh::kLongswordHilt;
        sword(7,right,CombatSwordBladeGeometry(),h.centerY,h.length,h.diameter,.52f,primary);
    }
    if (mask&0x2u) {
        part(170,Mount::ShieldPalm,Finish::Shield,{0.f,0.f,.11f},{.52f,.76f,.12f});
        part(171,Mount::ShieldPalm,metal,{0.f,0.f,.19f},{.22f,.22f,.10f});
    }
}
} // namespace isekai::culture::distant

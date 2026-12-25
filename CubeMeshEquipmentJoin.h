#pragma once

#include "CubeMeshRigidSpan.h"
#include "CubeRigWaistConnection.h"

namespace CubeMesh::Attachment {
// Unit cylinders are Y-long *before* rotation. Express a crossguard in grip
// space and convert once, rather than interchanging its length and diameter.
struct Crossguard {
    float span, thickness, depth;
    constexpr DirectX::XMFLOAT3 CylinderSize() const { return {thickness,span,depth}; }
};
inline constexpr Crossguard SwordGuard{.56f,.10f,.10f}, GreatGuard{.74f,.14f,.14f},
    RelicGuard{.72f,.12f,.13f}, DaggerGuard{.31f,.08f,.10f};
inline constexpr DirectX::XMFLOAT3 CrossguardRoll{0,0,DirectX::XM_PIDIV2};
struct Quillon {
    float offset; DirectX::XMFLOAT3 size;
    constexpr DirectX::XMFLOAT3 Center(float side) const { return {side*offset,.075f,0}; }
    constexpr DirectX::XMFLOAT3 Roll(float side) const { return {0,0,-side*DirectX::XM_PIDIV2}; }
};
inline constexpr Quillon SwordCap{.30f,{.15f,.19f,.14f}}, GreatCap{.40f,{.19f,.23f,.16f}};

inline constexpr DirectX::XMFLOAT3 QuiltSize{.52f,.54f,.085f}, QuiltTrimSize{.46f,.025f,.018f};
inline constexpr DirectX::XMFLOAT3 QuiltCenter(float chestFront) {return {0,.02f,chestFront+.5f*QuiltSize.z-.015f};}
inline constexpr DirectX::XMFLOAT3 QuiltTrim(float chestFront,int row) {
    const auto panel=QuiltCenter(chestFront);
    return {0,panel.y+row*(QuiltSize.y*.2f),panel.z+.5f*QuiltSize.z+.5f*QuiltTrimSize.z-.006f};
}

// Each tail is one rigid, pre-bound pelvis mesh. Its proximal endpoint is
// inside the pelvis, and its optional differently coloured tip shares the
// distal endpoint. No frame-time IK or change to combat/actor collisions.
struct TailBind {
    DirectX::XMFLOAT3 mount, tip;
    DirectX::XMFLOAT4X4 local;
    TailBind(float mountX, DirectX::XMFLOAT3 distal, float width, float depth)
      : mount{mountX,isekai::character::kCubeRigPelvisBoxCenter.y,
            -.5f*isekai::character::kCubeRigPelvisBoxSize.z+.025f},tip(distal) {
        DirectX::XMMATRIX span=DirectX::XMMatrixIdentity();
        TryFitRigidSpan(DirectX::XMLoadFloat3(&mount),DirectX::XMLoadFloat3(&tip),
            DirectX::XMMatrixIdentity(),width,depth,.012f,span);
        DirectX::XMStoreFloat4x4(&local,span);
    }
};
inline const TailBind& FoxTail(){static const TailBind t(.13f,{.50f,-.12f,-.58f},.23f,.23f);return t;}
inline const TailBind& CanineTail(){static const TailBind t(0,{0,.16f,-.53f},.13f,.13f);return t;}
inline const TailBind& LizardTail(){static const TailBind t(0,{0,-.25f,-.76f},.18f,.18f);return t;}
inline const TailBind& DemonTail(){static const TailBind t(-.04f,{-.16f,-.22f,-.66f},.13f,.13f);return t;}
}

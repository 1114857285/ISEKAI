#pragma once

#include "CubeMeshRigidSpan.h"
#include "CubeRigAnimationRuntime.h"
#include "CubeRigWaistConnection.h"
#include <algorithm>
#include <array>

// AI_NAV_CUBEMESH_HUMANOID_BIND: one-influence rigid skin for a cube body.
// A mesh along a real bone has a constant bind matrix in that joint's space.
// Only pieces bridging independent hosts (e.g. a tunic seam) need posed spans.
namespace CubeMesh {
using HumanoidJoint = CubeRigAnimation::CubeRigNodeId;
struct LimbBind {
    uint32_t partId;
    HumanoidJoint parent, end;
    float width, depth;
    bool arm;
};
inline constexpr std::array<LimbBind, 8> kBodyLimbs{{
    { 6, HumanoidJoint::LeftShoulder,  HumanoidJoint::LeftElbow,  .15f,.15f,true},
    { 7, HumanoidJoint::LeftElbow,     HumanoidJoint::LeftWrist,  .14f,.14f,true},
    { 9, HumanoidJoint::RightShoulder, HumanoidJoint::RightElbow, .15f,.15f,true},
    {10, HumanoidJoint::RightElbow,    HumanoidJoint::RightWrist, .14f,.14f,true},
    {12, HumanoidJoint::LeftHip,       HumanoidJoint::LeftKnee,   .19f,.19f,false},
    {13, HumanoidJoint::LeftKnee,      HumanoidJoint::LeftAnkle,  .17f,.17f,false},
    {15, HumanoidJoint::RightHip,      HumanoidJoint::RightKnee,  .19f,.19f,false},
    {16, HumanoidJoint::RightKnee,     HumanoidJoint::RightAnkle, .17f,.17f,false}
}};
constexpr DirectX::XMFLOAT3 ChestNeckMount(float chestHeight) noexcept {
    return {0.f,isekai::character::kCubeRigChestBoxCenter.y + chestHeight*.5f - .025f,0.f};
}
constexpr DirectX::XMFLOAT3 SkullNeckMount(float headHeight) noexcept {
    return {0.f,-headHeight*.5f + .025f,0.f};
}

// CubeMesh skulls have a much larger lever arm than the source character.
// Locate the actual skull base on the neck chain; the face, hairstyle and
// headgear all follow the corrected matrix instead of chasing separate pivots.
inline void SeatNeutralSkullAtNeck(DirectX::FXMMATRIX neck, float headHeight,
        DirectX::XMMATRIX& skull) noexcept {
    using namespace DirectX;
    const auto delta=skull.r[3]-neck.r[3];
    const float length=XMVectorGetX(XMVector3Length(delta));
    if(!std::isfinite(length)||length<1.e-4f) return;
    const auto bindMount=SkullNeckMount(headHeight);
    const auto offset=XMLoadFloat3(&bindMount);
    const float baseDistance=(std::min)(length,
        (std::max)(.012f,length-(headHeight*.5f-.025f)));
    const auto mount=neck.r[3]+delta*(baseDistance/length);
    skull.r[3]=XMVectorSetW(mount-XMVector3TransformNormal(offset,skull),1.f);
}
constexpr DirectX::XMFLOAT2 NeckSectionForSkull(const DirectX::XMFLOAT3& size) noexcept {
    // Preserve the smaller human neck silhouette while giving broader skulls
    // a correspondingly larger attachment cross-section.
    return {std::clamp(.44f*size.x,.15f,.195f),std::clamp(.39f*size.z,.14f,.172f)};
}
static_assert([]() constexpr {
    for (const auto& limb : kBodyLimbs) {
        const auto& child = CubeRigAnimation::kCubeRigV1NodeSpecs[static_cast<size_t>(limb.end)-1];
        if (child.parent != limb.parent || child.id != limb.end ||
            child.restLocalPosition.y >= 0.0f) return false;
    }
    return true;
}(), "A rigid limb binds one real parent/child interval");

inline const DirectX::XMFLOAT4X4& LimbLocalSkin(size_t index, bool goblin) {
    using namespace DirectX;
    // Built once per body shape, never fit to the current clip or activation.
    static const auto locals = [] {
        std::array<std::array<XMFLOAT4X4, kBodyLimbs.size()>, 2> out{};
        for (size_t shape = 0; shape < out.size(); ++shape) {
            for (size_t i = 0; i < kBodyLimbs.size(); ++i) {
                const auto& limb = kBodyLimbs[i];
                const auto& child = *CubeRigAnimation::FindCubeRigNodeSpec(limb.end);
                XMMATRIX matrix = XMMatrixIdentity();
                const bool wide = shape == 1 && limb.arm;
                const bool upperArm = limb.parent == HumanoidJoint::LeftShoulder || limb.parent == HumanoidJoint::RightShoulder;
                TryFitRigidSpan(XMVectorZero(), XMLoadFloat3(&child.restLocalPosition), XMMatrixIdentity(),
                    limb.width + (wide && upperArm ? .01f : 0.f), limb.depth, wide ? .034f : .015f, matrix);
                XMStoreFloat4x4(&out[shape][i], matrix);
            }
        }
        return out;
    }();
    return locals[goblin ? 1 : 0][index];
}

struct RigidBoxBind {
    DirectX::XMFLOAT3 center, size;
    DirectX::XMMATRIX On(DirectX::FXMMATRIX joint) const noexcept {
        return DirectX::XMMatrixScaling(size.x,size.y,size.z) *
            DirectX::XMMatrixTranslation(center.x,center.y,center.z) * joint;
    }
};
struct BootBind {
    RigidBoxBind whole, heel, toe;
};

inline BootBind MakeBootBind(bool large, bool right) noexcept {
    // Preserve the authored outline in bind pose. The rear half belongs to the
    // ankle; the overlapping front half bends around the actual metatarsal.
    const auto& pivot = CubeRigAnimation::FindCubeRigNodeSpec(
        right ? HumanoidJoint::RightFootSocket : HumanoidJoint::LeftFootSocket)->restLocalPosition;
    const RigidBoxBind whole = {{large ? (right ? .01f : -.01f) : 0.f, 0.f, large ? .13f : .08f},
        {large ? .27f : .22f, large ? .13f : .12f, large ? .40f : .32f}};
    const float back = whole.center.z - whole.size.z * .5f, front = whole.center.z + whole.size.z * .5f;
    constexpr float overlap = .015f;
    return {whole, {{pivot.x + whole.center.x,pivot.y,pivot.z + (back + overlap)*.5f},
                    {whole.size.x,whole.size.y,overlap-back}},
                   {{whole.center.x,0.f,(front - overlap)*.5f},
                    {whole.size.x,whole.size.y,front+overlap}}};
}

inline bool BootToeArticulates(DirectX::FXMMATRIX ankle, DirectX::CXMMATRIX toe) noexcept {
    using namespace DirectX;
    // Old clips have an identity toe local. For them reuse the exact old
    // one-piece draw and support frame, avoiding a split seam or extra draws.
    const auto distance = [](FXMVECTOR a,FXMVECTOR b) { return XMVectorGetX(XMVector3LengthSq(a-b)); };
    return distance(ankle.r[1],toe.r[1]) + distance(ankle.r[2],toe.r[2]) > 1.e-7f;
}
inline float BootBottomY(DirectX::FXMMATRIX box) noexcept {
    using namespace DirectX;
    return XMVectorGetY(box.r[3]) - .5f * (std::fabs(XMVectorGetY(box.r[0])) +
        std::fabs(XMVectorGetY(box.r[1])) + std::fabs(XMVectorGetY(box.r[2])));
}
inline DirectX::XMFLOAT3 BootSole(const BootBind& bind, DirectX::FXMMATRIX ankle,
        DirectX::CXMMATRIX toe, DirectX::CXMMATRIX toWorld) noexcept {
    using namespace DirectX;
    // X/Z stays a continuous probe beneath the middle of the shoe; the height
    // is the lowest rendered surface, not a guess from the foot/toe pivot.
    const XMMATRIX whole = bind.whole.On(toe) * toWorld;
    float y = BootBottomY(whole);
    if (BootToeArticulates(ankle,toe)) {
        y = (std::min)(BootBottomY(bind.heel.On(ankle)*toWorld), BootBottomY(bind.toe.On(toe)*toWorld));
    }
    return {XMVectorGetX(whole.r[3]), y, XMVectorGetZ(whole.r[3])};
}
}

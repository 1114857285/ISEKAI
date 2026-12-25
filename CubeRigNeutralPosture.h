#pragma once

#include "CubeRigAnimationRuntime.h"
#include <algorithm>
#include <cmath>

namespace CubeRigAnimation {
struct PostureAngles { float pitch = 0.f, yaw = 0.f, roll = 0.f; };

// All angles are actor/model relative. The motor owns world heading.
inline PostureAngles ReadNeutralPostureAngles(DirectX::FXMMATRIX model) noexcept {
    using namespace DirectX;
    const XMVECTOR forward=XMVector3Normalize(model.r[2]);
    const float x=XMVectorGetX(forward), y=XMVectorGetY(forward), z=XMVectorGetZ(forward);
    const float horizontal=std::hypot(x,z);
    if (!std::isfinite(horizontal) || !std::isfinite(y) || horizontal < 1.e-4f) return {};
    const float yaw=std::atan2(x,z);
    const XMVECTOR up=XMVector3TransformNormal(XMVector3Normalize(model.r[1]),XMMatrixRotationY(-yaw));
    return {std::atan2(-y,horizontal),yaw,std::atan2(-XMVectorGetX(up),XMVectorGetY(up))};
}

// Four semantic joints only: one chain, no root, leg, timestamp or clip edits.
// Keep intentional forward drive on a run, cut sideways drift and counter the
// head's inherited turn in model space rather than double-filtering the pelvis.
inline bool AdaptNeutralLargeHeadPosture(CubeRigV1Pose& pose, float runWeight) noexcept {
    using namespace DirectX;
    constexpr CubeRigNodeId chain[] = {CubeRigNodeId::Root,CubeRigNodeId::Hips,CubeRigNodeId::Spine,
        CubeRigNodeId::Chest,CubeRigNodeId::Neck,CubeRigNodeId::Head};
    for (auto joint:chain) if(!pose.local[CubeRigNodeIndex(joint)].valid) return false;
    constexpr float radians=XM_PI/180.f;
    const float run=std::clamp(runWeight,0.f,1.f);
    XMMATRIX parent=XMMatrixIdentity();
    for(size_t i=0;i<std::size(chain);++i){
        const size_t index=CubeRigNodeIndex(chain[i]);
        auto& local=pose.local[index];
        const auto source=CubeRigNormalizeQuaternionOrIdentity(local.rotation);
        XMMATRIX world=XMMatrixRotationQuaternion(XMLoadFloat4(&source))*parent;
        if(i>=2){
            const auto poseAngles=ReadNeutralPostureAngles(world);
            PostureAngles target=poseAngles;
            if(i<=3) {
                const bool chest=i==3;
                target.pitch=std::clamp(poseAngles.pitch*(chest?.60f:.72f),-2.5f*radians,(7.5f+5.f*run)*radians);
                target.roll=std::clamp(poseAngles.roll*(chest?.50f:.67f),-5.f*radians,5.f*radians);
                // Preserve counter-rotation; base locomotion already moderates yaw.
            } else if(i==4) {
                target.pitch=std::clamp(poseAngles.pitch*.62f,-5.f*radians,8.f*radians);
                target.roll=std::clamp(poseAngles.roll*.55f,-4.f*radians,4.f*radians);
            } else {
                target.pitch=std::clamp(poseAngles.pitch*.36f,-4.f*radians,6.f*radians);
                target.roll=std::clamp(poseAngles.roll*.32f,-3.5f*radians,3.5f*radians);
                target.yaw=std::clamp(poseAngles.yaw*.64f,-12.f*radians,12.f*radians);
            }
            world=XMMatrixRotationRollPitchYaw(target.pitch,target.yaw,target.roll);
            XMStoreFloat4(&local.rotation,XMQuaternionNormalize(XMQuaternionRotationMatrix(world*XMMatrixTranspose(parent))));
            pose.model[index]={};
        }
        parent=world;
    }
    return true;
}
}

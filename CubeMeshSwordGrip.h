#pragma once

#include "CubeMeshRigidSpan.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace CubeMesh {
struct SwordHilt {
    float centerY, length, diameter;
    constexpr DirectX::XMFLOAT3 Center() const { return {0.f,centerY,0.f}; }
    constexpr DirectX::XMFLOAT3 Size() const { return {diameter,length,diameter}; }
};
// Both the leather cylinder and the visible hand use these physical dimensions.
inline constexpr SwordHilt kLongswordHilt{-.08f,.30f,.105f};
inline constexpr float kSwordGripHalfHandY=.054f;
inline constexpr float kSwordGripMaxWristSpan=.125f;

struct SwordGripPose {
    DirectX::XMMATRIX frame;
    DirectX::XMVECTOR palmModel;
    DirectX::XMFLOAT3 wristGoalInHilt{};
    float wristRadius=0.f;
    DirectX::XMMATRIX fist;
};

// Model-space presentation only. The shaft is immutable. Choose the outside
// facing the existing wrist; clamp the hand length inside the leather wrap.
inline bool BuildSwordGripPose(DirectX::FXMMATRIX hilt,DirectX::CXMMATRIX wrist,
    const SwordHilt& dims,SwordGripPose& out,float minimumY=-std::numeric_limits<float>::infinity(),
    float maximumY=std::numeric_limits<float>::infinity()) {
    using namespace DirectX;
    if(XMMatrixIsNaN(hilt)||XMMatrixIsInfinite(hilt)||XMMatrixIsNaN(wrist)||XMMatrixIsInfinite(wrist)||
        !(dims.length>2.f*(kSwordGripHalfHandY+.018f))||!(dims.diameter>.04f&&dims.diameter<.18f)||
        !std::isfinite(dims.centerY)) return false;
    const float det=XMVectorGetX(XMMatrixDeterminant(hilt));
    if(!(std::abs(det)>1.e-5f)) return false;
    const XMMATRIX inverse=XMMatrixInverse(nullptr,hilt);
    XMFLOAT3 w{};
    XMStoreFloat3(&w,XMVector3TransformCoord(wrist.r[3],inverse));
    const float radialLength=std::hypot(w.x,w.z);
    if(!std::isfinite(radialLength)||!std::isfinite(w.y))return false;
    float radialX=w.x,radialZ=w.z;
    if(radialLength<.02f) {
        XMFLOAT3 forward{};
        XMStoreFloat3(&forward,XMVector3TransformNormal(wrist.r[2],inverse));
        radialX=forward.x;radialZ=forward.z;
        if(std::hypot(radialX,radialZ)<.02f){radialX=0.f;radialZ=1.f;}
    }
    const float endSpace=kSwordGripHalfHandY+.020f;
    const float lower=(std::max)(minimumY,dims.centerY-dims.length*.5f+endSpace);
    const float upper=(std::min)(maximumY,dims.centerY+dims.length*.5f-endSpace);
    if(!(lower<=upper)) return false;
    const float y=std::clamp(w.y,lower,upper);
    const float r=.5f*dims.diameter, palmZ=r+.019f;
    SwordGripPose next{};
    next.frame=XMMatrixRotationY(std::atan2(radialX,radialZ))*XMMatrixTranslation(0.f,y,0.f)*hilt;
    next.palmModel=XMVector3TransformCoord(XMVectorSet(0.f,0.f,palmZ,1.f),next.frame);
    const float radialDenom=std::hypot(radialX,radialZ);
    next.wristGoalInHilt={(r+.063f)*radialX/radialDenom,y,(r+.063f)*radialZ/radialDenom};
    next.wristRadius=radialLength;
    // One square fist, no visible digits. It occludes the middle of the wrap
    // from every view while leaving the pommel and guard ends readable.
    next.fist=XMMatrixScaling(2.f*r+.036f,2.f*kSwordGripHalfHandY,2.f*r+.046f)*
        XMMatrixTranslation(0.f,0.f,.015f)*next.frame;
    out=next;
    return true;
}
} // namespace CubeMesh

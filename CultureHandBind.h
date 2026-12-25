#pragma once

#include "CubeMeshRigidSpan.h"

namespace isekai::culture {
inline constexpr DirectX::XMFLOAT3 kHandSize{.15f,.12f,.14f};
inline constexpr float kHandWristOverlap=.015f;

inline constexpr bool RetainArticulatedHand(bool preview,bool nockedArrow,bool gesture) noexcept {
    return preview || nockedArrow || gesture;
}

// Preserve the actual palm used by shields and support bindings. The hands
// for separately socket-fitted weapons (e.g. swords) use their original grip
// frame instead. Neither path writes to the skeleton or equipped object.
inline DirectX::XMMATRIX ClosedWristHand(DirectX::FXMMATRIX wrist,DirectX::XMFLOAT3 palmLocal,
    bool fromKnuckles) noexcept {
    using namespace DirectX;
    XMMATRIX span{};
    if (fromKnuckles && CubeMesh::TryFitRigidSpan(XMVectorZero(),XMLoadFloat3(&palmLocal)*2.f,
        XMMatrixIdentity(),kHandSize.x,kHandSize.z,kHandWristOverlap,span))
        return span*wrist;
    return XMMatrixScaling(kHandSize.x,kHandSize.y,kHandSize.z)*
        XMMatrixTranslation(palmLocal.x,palmLocal.y,palmLocal.z)*wrist;
}
}

#pragma once

#include <DirectXMath.h>
#include <cmath>

namespace CubeMesh {
// Fit a unit cube between two attachment points in the *posed* model. Its
// transverse axes follow the supporting bone, not world up, so rolling a
// forearm also rolls the sleeve. The positive Y face is at the proximal end.
// All three row lengths are full dimensions. Never feeds back into the rig.
inline bool TryFitRigidSpan(DirectX::FXMVECTOR start, DirectX::FXMVECTOR end,
    DirectX::FXMMATRIX support, float width, float depth, float overlap,
    DirectX::XMMATRIX& result) noexcept {
    using namespace DirectX;
    if (!(width > 0 && depth > 0 && overlap >= 0) ||
        !std::isfinite(width) || !std::isfinite(depth) || !std::isfinite(overlap)) return false;
    const XMVECTOR delta = XMVectorSetW(XMVectorSubtract(start, end), 0);
    const float length = XMVectorGetX(XMVector3Length(delta));
    if (!(length > 1.e-5f) || !std::isfinite(length)) return false;
    const XMVECTOR y = XMVectorScale(delta, 1.0f / length);
    // Project bone forward onto the transverse plane. If forward is axial,
    // project the other bone axis instead (no camera/world-axis dependency).
    XMVECTOR x = XMVector3Cross(y, support.r[2]);
    if (XMVectorGetX(XMVector3LengthSq(x)) < 1.e-6f)
        x = XMVectorSubtract(support.r[0], XMVectorMultiply(y, XMVector3Dot(y, support.r[0])));
    const float xLength = XMVectorGetX(XMVector3Length(x));
    if (!(xLength > 1.e-6f) || !std::isfinite(xLength)) return false;
    x = XMVectorSetW(XMVectorScale(x, 1.0f / xLength), 0);
    result.r[0] = XMVectorScale(x, width);
    result.r[1] = XMVectorScale(y, length + 2.0f * overlap);
    result.r[2] = XMVectorScale(XMVector3Cross(x, y), depth);
    result.r[3] = XMVectorSetW(XMVectorLerp(start, end, 0.5f), 1);
    return true;
}
}

#pragma once
#include "AiNativeSurfaceObservation.h"

namespace RenderShadowCasterClip {
inline bool OverlapsCascadeXY(const AiNativeSurfaceObservation::Bounds& localBounds,
    const DirectX::XMFLOAT4X4& world, const DirectX::XMFLOAT4X4& lightProjection,
    float diagnosticOutwardScale = 0.0f) {
    DirectX::XMFLOAT4X4 localToLight;
    DirectX::XMStoreFloat4x4(&localToLight,
        DirectX::XMLoadFloat4x4(&world) * DirectX::XMLoadFloat4x4(&lightProjection));
    AiNativeSurfaceObservation::Bounds lightBounds;
    if (AiNativeSurfaceObservation::TransformLoadedLocalBounds(localBounds, &localToLight._11, 16, lightBounds) !=
        AiNativeSurfaceObservation::Error::None) return true;

    // Only the orthographic light's X/Y footprint matters. A caster outside
    // the player camera can still shadow a visible surface along the light ray.
    constexpr float edgeGuard = 0.08f;
    constexpr float edge = 1.0f + edgeGuard;
    // Verification-only allowance corresponding to the GPU support-box test:
    // abs(center)+extent equals the maximum absolute corner on that axis.
    const float edgeX = edge + diagnosticOutwardScale *
        (1.0f + (std::max)(std::abs(lightBounds.minimum.x), std::abs(lightBounds.maximum.x)));
    const float edgeY = edge + diagnosticOutwardScale *
        (1.0f + (std::max)(std::abs(lightBounds.minimum.y), std::abs(lightBounds.maximum.y)));
    return lightBounds.maximum.x >= -edgeX && lightBounds.minimum.x <= edgeX &&
        lightBounds.maximum.y >= -edgeY && lightBounds.minimum.y <= edgeY;
}
} // namespace RenderShadowCasterClip

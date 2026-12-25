#pragma once

#include <DirectXMath.h>

class RenderScene;

namespace CrownCity {

// The rig is authored at 18.04 m to the crown. Keep the neutral pose at
// asset scale for previews, and use the same world scale for both giants.
inline constexpr float giantScale = 2.65f;
inline constexpr float travellerScale = .102f;
inline constexpr float ascensionSeconds = 2.85f;
inline constexpr float giantAimHeight = 8.85f * giantScale;

// AI_NAV_CROWN_AVATAR: metres, radians, seconds. Foot follows the controller
// even in flight; positive pitch points above the local +Z horizon.
struct AvatarPose {
    DirectX::XMFLOAT3 foot{};
    float yaw = 0, pitch = 0, clock = 0;
    float forward = 0, lateral = 0, rise = 0; // signed, normalized
    // Keep charge at its released value while release counts down from
    // 1 to 0 in .48 s. Pulse counts down in .78 s; impact is at .30 s.
    float charge = 0, release = 0, pulse = 0, ram = 0;
    // Normalized time through the transformation and its physical scale.
    // World scale multiplies the complete pose, including the casting socket.
    float awakening = 1, scale = 1;
};

void DrawAvatar(RenderScene&, const AvatarPose&);
void DrawDeity(RenderScene&, const AvatarPose&);
// World-space leading edge, not the centre of the held sphere.
DirectX::XMFLOAT3 CastingPoint(const AvatarPose&);

} // namespace CrownCity

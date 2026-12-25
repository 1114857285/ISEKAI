#pragma once

#include "IsekaiCastleMapLayout.h"

#include <array>
#include <cmath>

namespace IsekaiHighridgeSiegeWheels {
struct Axles { double hubX, y, rearZ, frontZ, radius; };
#define ISEKAI_SIEGE_WHEEL_LAYOUT(type,x,y,rear,front,r) inline constexpr Axles k##type{x,y,rear,front,r};
#include "IsekaiHighridgeSiegeWheelLayout.inl"
#undef ISEKAI_SIEGE_WHEEL_LAYOUT
static_assert(kRam.rearZ<0 && kRam.frontZ>0 && kRam.radius>0);
static_assert(kCinder.rearZ<0 && kCinder.frontZ>0 && kCinder.radius>0);

inline constexpr std::array<const char*,4> kAssets{{
	"Res/IsekaiSandbox/AssetCandidates/HighridgeRollingWorks20261127/ram_chassis.glb",
	"Res/IsekaiSandbox/AssetCandidates/HighridgeRollingWorks20261127/ram_axle.glb",
	"Res/IsekaiSandbox/AssetCandidates/HighridgeRollingWorks20261127/cinder_chassis.glb",
	"Res/IsekaiSandbox/AssetCandidates/HighridgeRollingWorks20261127/cinder_axle.glb",
}};

// Both authored tracks run straight along +Z. Accumulate only the distance
// between published chassis poses, including the supported grade, never time,
// operation windup, collision reprobes or an unpublished transport request.
inline float Advance(float roll,IsekaiCastleMap::Point from,IsekaiCastleMap::Point to,Axles axles) {
	if (!std::isfinite(roll) || !std::isfinite(from.z) || !std::isfinite(to.z) ||
		!std::isfinite(from.y) || !std::isfinite(to.y) || from.x!=to.x || !std::isfinite(from.x) ||
		!(to.z>from.z) || !(axles.radius>0)) return roll;
	constexpr double tau=6.28318530717958647692;
	const auto distance=std::hypot(double(to.z)-from.z,double(to.y)-from.y);
	return static_cast<float>(std::fmod(double(roll)+distance/axles.radius,tau));
}
}

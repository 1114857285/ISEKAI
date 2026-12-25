#pragma once

#include "IsekaiCastleSiegeAim.h"

namespace IsekaiMistbankBoltPresentation {
using IsekaiCastleMap::Point;
using IsekaiCastleMap::SiegeHeading;
using IsekaiCastleMap::FiniteAimPoint;

// Local Y above the legacy head pivot. The authored rail top is .123 m
// and the stock is .082 m high; the shared bolt sits in the middle channel.
inline constexpr float kChannelHeight=.140f;
inline constexpr float kAssemblyTravel=.11f;
inline constexpr float kBoltVisualScale=1.45f;

struct View {
	Point head,forward,up;
	std::optional<Point> loadedBolt;
};

// Matches DirectX row-vector RotationX(pitch) * RotationY(yaw). Align the
// visual channel to the original launch origin, not the other way around.
inline std::optional<View> Read(Point nativeMuzzle,SiegeHeading heading,
	bool active,bool winding,bool operatorReady,unsigned ammo,float remaining,float windup) {
	if (!FiniteAimPoint(nativeMuzzle) || !std::isfinite(heading.pitch) || !std::isfinite(heading.yaw)) return {};
	const float sp=std::sin(heading.pitch),cp=std::cos(heading.pitch);
	const float sy=std::sin(heading.yaw),cy=std::cos(heading.yaw);
	const Point up{sp*sy,cp,sp*cy};
	const Point forward{cp*sy,-sp,cp*cy};
	View result{{nativeMuzzle.x-kChannelHeight*up.x,nativeMuzzle.y-kChannelHeight*up.y,nativeMuzzle.z-kChannelHeight*up.z},
		forward,up,{}};
	if (active && winding && operatorReady && ammo && std::isfinite(windup) && windup>0.f &&
		std::isfinite(remaining) && remaining>0.f && remaining<=windup) {
		const float t=remaining/windup;
		const float tail=kAssemblyTravel*t*t*(3.f-2.f*t);
		result.loadedBolt=Point{nativeMuzzle.x-tail*forward.x,nativeMuzzle.y-tail*forward.y,nativeMuzzle.z-tail*forward.z};
	}
	return result;
}
}

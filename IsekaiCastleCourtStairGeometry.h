#pragma once

#include "IsekaiCastleMapLayout.h"

namespace IsekaiCastleMap {
inline constexpr float kCourtStairAxis = 13.6f, kCourtStairHalfWidth = 1.75f;
inline constexpr unsigned kCourtStairSteps = 20;
inline constexpr float kCourtStairTread = .86f, kCourtStairFront = 5.20f;
inline constexpr float kCourtStairRise = (kWallWalkY-kCourtY)/kCourtStairSteps;

inline constexpr float StairAxisX(unsigned lane) { return lane == 1 ? -kCourtStairAxis : kCourtStairAxis; }
inline constexpr Bounds CourtStairTreadBounds(unsigned lane,unsigned step) {
	const float x=StairAxisX(lane);
	const float z=kCourtStairFront+kCourtStairTread*step;
	const float upper=kWallWalkY-kCourtStairRise*step;
	return {{x-kCourtStairHalfWidth,kCourtY-.03f,z},{x+kCourtStairHalfWidth,upper,z+kCourtStairTread}};
}
}

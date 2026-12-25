#pragma once

#include "IsekaiCastleMapLayout.h"

namespace IsekaiMistbankSouthFront {
using IsekaiCastleMap::Bounds;
using IsekaiCastleMap::Point;
using IsekaiCastleMap::Blend;
using IsekaiCastleMap::Smooth;

inline constexpr float kWalkAxisZ=-6.25f,kWalkWidth=2.8f;
inline constexpr float kCutDepth=1.60f;
inline constexpr float kDitchStart=54.f,kDitchEnd=135.f,kDitchBankReach=5.10f;
inline constexpr float kDitchCrossingClear=1.60f,kDitchAxisSwing=1.85f,kDitchCenterZ=-16.5f;
inline constexpr float kCrossingRampStart=-31.f,kCrossingRampFull=-19.f,kCrossingOuterHalf=3.20f;
inline constexpr float DitchOffsetZ(int side) { return side>0 ? -.90f : .50f; }
inline constexpr std::array<float,2> kCrossings{67.5f,103.5f}; // signed mirror on two wings

inline float DryDitchAxis(float x) {
	return kDitchCenterZ+kDitchAxisSwing*std::sin(std::fabs(x)*.063f)+DitchOffsetZ(x>0.f ? 1 : -1);
}
inline float FootWalk(float x,float z) {
	const float across=std::fabs(x);
	// Seat the whole walk plus the adjacent terrain sample so its two
	// side lanes do not interpolate with an ungraded bank vertex.
	return Smooth(44.f,54.f,across)*(1.f-Smooth(125.f,135.f,across))*
		(1.f-Smooth(kWalkWidth*.5f+IsekaiCastleMap::kFieldSpacing,4.35f,std::fabs(z-kWalkAxisZ)));
}
inline float CrossingRamp(float x,float z) {
	float width=0.f;
	for (float road:kCrossings)
		width=(std::max)(width,1.f-Smooth(kWalkWidth*.5f,kCrossingOuterHalf,std::fabs(std::fabs(x)-road)));
	return width*Smooth(kCrossingRampStart,kCrossingRampFull,z)*(1.f-Smooth(kWalkAxisZ,-3.6f,z));
}
inline float DitchCut(float x,float z) {
	const float across=std::fabs(x);
	float continuity=Smooth(kDitchStart,60.f,across)*(1.f-Smooth(124.f,kDitchEnd,across));
	for (float road:kCrossings) continuity*=Smooth(kDitchCrossingClear,4.3f,std::fabs(across-road));
	return continuity*(1.f-Smooth(1.30f,kDitchBankReach,std::fabs(z-DryDitchAxis(x))));
}
inline float SeatTerrain(float height,float x,float z) {
	const float shelf=IsekaiCastleMap::kCourtY+.20f*std::sin(.066f*x);
	const float road=Blend(height,shelf,(std::max)(FootWalk(x,z),CrossingRamp(x,z)));
	// A local hill must not lift the ditch floor back to the walking shelf.
	// Cut from the lower datum and fade into the original banks.
	return Blend(road,(std::min)(height,shelf)-kCutDepth,DitchCut(x,z));
}

// Masonry seat at the throat; neither the opening nor its destructible leaf
// belongs to these solids. The service walk has its own uninterrupted width.
inline constexpr std::array<Bounds,2> kGateFeet{{
	{{-6.48f,1.88f,-3.26f},{-3.87f,3.07f,-2.76f}},
	{{4.18f,1.88f,-3.26f},{6.72f,3.07f,-2.76f}} // outside ram plus crew allowance
}};
inline constexpr std::array<float,6> kFootStations{43.4f,57.6f,75.2f,91.8f,110.5f,125.4f};
// Components share the outer edge of the original curtain (z≈-2.85 m).
// Sample its ground at each foot: no floating homogeneous strip.
template<class Height,class Emit>
void ForEachCurtainFoot(Height height,Emit emit) {
	for (int side:{-1,1}) for (std::size_t i=0;i<kFootStations.size();++i) {
		const float x=side*kFootStations[i]+(side>0 ? 1.05f : 0.f);
		const float base=height(x,-3.38f);
		emit(side,i,false,Bounds{{x-1.16f,base-.85f,-3.65f},{x+1.16f,base+.48f,-2.65f}});
		emit(side,i,true,Bounds{{x-.91f,base+.48f,-3.40f},{x+.91f,base+1.34f,-2.65f}});
	}
}
}

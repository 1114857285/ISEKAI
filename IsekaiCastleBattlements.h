#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleSiegeFlight.h"

namespace IsekaiCastleMap {

inline constexpr const char* kFrontBattlementArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakBattlements20261126/cloudbreak_battlements.glb";

// Dimensions are metres, measured against the project's 1.80 m humanoid.
// Leave the old footprint and ladder openings intact. A low continuous
// sill remains above the ordinary character step height; only the upper
// stone piers alternate with genuinely open firing gaps.
inline constexpr float kBattlementSillHeight=.58f;
inline constexpr float kBattlementFullHeight=1.23f;
inline constexpr float kBattlementBatteryShoulderHeight=.78f;
inline constexpr float kBattlementPierWidth=.92f;
inline constexpr float kBattlementBayPitch=2.98f;
inline constexpr float kBattlementSightLead=.12f;
inline constexpr float kBattlementBoltFrontZ=kBoltBatteryOrigin.z+kBoltBatteryCenter.z-kBoltBatteryHalf.z;
inline constexpr float BattlementGapSightY() {
	return kWallWalkY+(kBattlementBatteryShoulderHeight+kBattlementSillHeight)*.5f;
}
inline constexpr bool BattlementGapHasBoltStand(float x) {
	const float inner=kFrontOuterZ+kFrontParapetDepth;
	const float dx=x-(kBoltBatteryOrigin.x+kBoltBatteryCenter.x);
	const float dy=BattlementGapSightY()-(kBoltBatteryOrigin.y+kBoltBatteryCenter.y);
	return kBattlementBoltFrontZ>inner+.02f && kBattlementBoltFrontZ<inner+kBattlementSightLead &&
		dx>-kBoltBatteryHalf.x && dx<kBoltBatteryHalf.x && dy>-kBoltBatteryHalf.y && dy<kBoltBatteryHalf.y;
}
enum class BattlementPart { Sill, Pier };

inline constexpr unsigned FrontBattlementBayCount(float width) {
	const auto count=static_cast<unsigned>(width/kBattlementBayPitch+.5f);
	return count==0 ? 1u : count;
}

inline constexpr float FrontBattlementPierHeight(float center) {
	// The raised wall battery has two deliberately lowered shoulders in its
	// diagonal sightlines. They are solid stone, not projectile exemptions.
	// Both intervals are local X where the aim fan crosses the existing sill.
	return (center>=-11.24f && center<=-5.40f) || (center>=13.20f && center<=15.90f)
		? kBattlementBatteryShoulderHeight : kBattlementFullHeight;
}

template<typename Visitor>
void ForEachFrontBattlement(Visitor&& visit) {
	for (std::size_t span=0;span<kFrontParapetSpans.size();++span) {
		const float left=kFrontParapetSpans[span][0], right=kFrontParapetSpans[span][1];
		const float depthEnd=kFrontOuterZ+kFrontParapetDepth;
		const float sillTop=kWallWalkY+kBattlementSillHeight;
		visit(BattlementPart::Sill,span,0u,Bounds{{left,kWallWalkY,kFrontOuterZ},{right,sillTop,depthEnd}});
		const float length=right-left;
		const unsigned bayCount=FrontBattlementBayCount(length);
		for (unsigned i=0;i<=bayCount;++i) {
			const float center=i==bayCount ? right : left+length*static_cast<float>(i)/static_cast<float>(bayCount);
			const float x0=i==0 ? left : center-kBattlementPierWidth*.5f;
			const float x1=i==bayCount ? right : center+kBattlementPierWidth*.5f;
			visit(BattlementPart::Pier,span,i,
				Bounds{{x0,sillTop,kFrontOuterZ},{x1,kWallWalkY+FrontBattlementPierHeight(center),depthEnd}});
		}
	}
}

}

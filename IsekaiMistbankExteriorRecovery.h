#pragma once

#include "IsekaiCastleGuardReentry.h"
#include "IsekaiMistbankDistrict.h"

namespace IsekaiMistbankExteriorRecovery {
using namespace IsekaiCastleMap;
using IsekaiSiegeTestMaps::CityWalls;
using IsekaiSiegeTestMaps::Map;

struct Domain {
	static constexpr bool AllowOverlapRetreat=false;
	bool Contains(Point p,float inset) const {
		return IsekaiSiegeTestMaps::InPlayArea(Map::City,p.x,p.z,inset);
	}
};
constexpr std::size_t kCurtainBoxes=2*std::size(CityWalls)-2;
constexpr std::size_t kSouthFootBoxes=4*IsekaiMistbankSouthFront::kFootStations.size()+
	IsekaiMistbankSouthFront::kGateFeet.size();
constexpr std::size_t kDitchBoxes=2*(IsekaiMistbankSouthFront::kCrossings.size()+1);
constexpr std::size_t kRampShoulders=4*IsekaiMistbankSouthFront::kCrossings.size();
using Guide=CastlePlanarRoute<Domain,kCurtainBoxes+kSouthFootBoxes+kDitchBoxes+kRampShoulders+
	std::tuple_size_v<LadderApronRoute::Obstacles>,2>;

// Include the live curtain wall and corner recipes. The southern seam is
// logically closed for this part of the route, even when a gate is open:
// the original apron planner is the only authority for entering a throat.
inline Guide::Obstacles Obstacles(const LadderApronRoute::Obstacles& apron) {
	static const auto base=[] {
		using namespace IsekaiSiegeTestMaps;
		Guide::Obstacles boxes{};
		std::size_t count=0;
		for (std::size_t i=1;i<std::size(CityWalls);++i) {
			ForEachCurtainPart(CityWalls[i-1],CityWalls[i],false,
				[&](const char* suffix,Bounds b,MasonryKind kind,bool collider) {
					if (collider && kind==MasonryKind::Wall && std::string_view(suffix)==".Stone") boxes[count++]=b;
				});
		}
		for (std::size_t i=1;i+1<std::size(CityWalls);++i) boxes[count++]=CurtainCorner(CityWalls[i],false);
		boxes[count++]=Bounds{{kCurtainSolids[0].lower.x,kCourtY,kFrontOuterZ},
			{kCurtainSolids[1].upper.x,kWallWalkY,kFrontInnerZ}};
		IsekaiMistbankSouthFront::ForEachCurtainFoot([](float x,float z){return TriangleHeight(Map::City,x,z);},
			[&](int,std::size_t,bool,Bounds b){boxes[count++]=b;});
		for (const auto& foot:IsekaiMistbankSouthFront::kGateFeet) boxes[count++]=foot;
		// The authored dry ditch is a terrain feature, not a missing wall
		// collider. Keep the high bank and both intentional ramps available
		// but do not ask ground AI to take a shallow diagonal into the cut.
		using namespace IsekaiMistbankSouthFront;
		for (int side:{-1,1}) {
			const auto band=[&](float from,float to) {
				const float xa=side*from,xb=side*to,edge=kDitchBankReach+kDitchAxisSwing;
				const float center=kDitchCenterZ+DitchOffsetZ(side);
				boxes[count++]=Bounds{{std::min(xa,xb),kCourtY-kCutDepth,center-edge},
					{std::max(xa,xb),kCourtY,center+edge}};
			};
			float start=kDitchStart;
			for (const auto x:kCrossings) { band(start,x-kDitchCrossingClear); start=x+kDitchCrossingClear; }
			band(start,kDitchEnd);
		}
		// The causeways carry the approach north/south, not sideways across
		// the embankments that lift them from the original flank terrain.
		for (int side:{-1,1}) for (const auto x:kCrossings) for (int edge:{-1,1}) {
			const float a=side*(x+edge*kWalkWidth*.5f),b=side*(x+edge*kCrossingOuterHalf);
			boxes[count++]=Bounds{{std::min(a,b),kCourtY-kCutDepth,kCrossingRampStart},
				{std::max(a,b),kCourtY,kDitchCenterZ+DitchOffsetZ(side)+kDitchBankReach+kDitchAxisSwing}};
		}
		return boxes;
	}();
	auto boxes=base;
	std::copy(apron.begin(),apron.end(),boxes.begin()+kCurtainBoxes+kSouthFootBoxes+kDitchBoxes+kRampShoulders);
	return boxes;
}

inline bool OutsideApproach(Point p) {
	return std::isfinite(p.y) && !IsekaiMistbankDistrict::Inside(p) && !OnGuardRecoveryFrontage(p) &&
		Domain{}.Contains(p,Guide::Clearance);
}

// Attackers already on the original southern apron must keep its lane,
// queue and equipment orders. Only the missing outer leg comes from here.
inline bool NeedsAttackHandoff(Map map,Point feet) {
	return map==Map::City && !LadderApronRoute::OnApron(feet) && OutsideApproach(feet);
}

inline bool HasAttackHandoffDuty(std::optional<IsekaiCastleBattle::Approach> selectedEntry,bool holdsBowCover) {
	// A selected approach can also be an existing staging order for working
	// gear, not permission to mount a ladder or cross an unopened portal.
	return selectedEntry.has_value() || holdsBowCover;
}

inline const std::array<std::optional<Point>,2>& ApronEnds() {
	static const auto ends=[] {
		using IsekaiSiegeTestMaps::TriangleHeight;
		const float z=kClimbingRoutes[0].staging.z;
		const float west=kCurtainSolids[0].lower.x+kGateWidth*.5f;
		const float east=kCurtainSolids[1].upper.x-kGateWidth*.5f;
		return std::array<std::optional<Point>,2>{
			Point{west,TriangleHeight(Map::City,west,z),z},Point{east,TriangleHeight(Map::City,east,z),z}};
	}();
	return ends;
}

inline std::optional<Point> Next(Guide& guide,Point feet,bool nativeTerrain,bool canReenter,
	float bodyRadius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters) {
	if (!nativeTerrain || !canReenter || !OutsideApproach(feet)) return {};
	std::size_t best=ApronEnds().size();
	guide.WithApproachCosts(ApronEnds(),[&](auto costs) {
		const auto length=costs(feet);
		if (std::isfinite(length[0]) || std::isfinite(length[1])) best=length[0]<=length[1] ? 0u : 1u;
	});
	if (best==ApronEnds().size()) {
		// Correct only an incidental overlap of the planning skin. Never
		// plan through a body-radius intersection with real masonry.
		return guide.RetreatFromPlanningMargin(feet,bodyRadius);
	}
	return guide.Next(feet,*ApronEnds()[best]);
}
}

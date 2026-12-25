#pragma once

#include "IsekaiCastleBattleRules.h"

#include <array>
#include <cmath>
#include <cstdint>

// Cloudbreak Castle: authored game content, metres, Y up. The fortress is
// mounted as its own scene; none of these coordinates describe the drill court.
namespace IsekaiCastleMap {
using IsekaiCastleBattle::Formation;
using IsekaiCastleBattle::Slot;
using IsekaiCastleBattle::Zone;

struct Point { float x, y, z; };
struct Bounds { Point lower, upper; };
struct Room { const char* id; Bounds inside; Point door; float width; };
struct TowerApproach { const char* id; Point staging, foot, crest, clearExit; };

inline constexpr const char* kLayer = "CloudbreakCastleBattlefield";
inline constexpr float kWorldOriginX = 8120.f, kWorldOriginZ = 0.f;
inline constexpr unsigned kTerrainResolution = 129;
inline constexpr float kFieldSpacing = 1.125f, kFieldHalfSpan = (kTerrainResolution - 1) * kFieldSpacing * .5f;
inline constexpr float kPlayerMeters = 1.80f;
inline constexpr std::uint64_t kTerrainOwner = 0x434c4442524b3031ull; // CLDBRK01
inline constexpr std::uint64_t kSourceRevision = 1;
inline constexpr float kCourtY = 2.40f, kWallWalkY = 8.40f;
inline constexpr float kFrontZ = -1.f, kNorthZ = 39.5f, kCurtainX = 31.4f;
inline constexpr float kGateX = -.5f, kGateWidth = 5.60f, kGateHeight = 4.80f;
// Author the equipment tail behind the infantry and bows, not in their
// spawn rows. Both the actual marshalling bodies and their crews use these.
inline constexpr float kRamCampZ=-55.10f, kRamLaneX=kGateX+2.10f, kRamCrewOffsetZ=-1.98f;
// Leave space for the full ready crew envelope behind the pitched rear of
// the carriage. The operation seat is separate and only used after docking.
inline constexpr float kCinderCampZ=kRamCampZ, kCinderTrackX=4.20f, kCinderTowOffsetZ=-2.80f;
inline constexpr float kCinderRightBankShift=1.86f;
inline constexpr float kRamBodyHalfWidth=1.064f, kRamTrafficShoulderOffset=2.46f;
inline constexpr float kRamMarchCrewOffsetZ=-2.55f;
inline constexpr float kLadderCampZ=-52.60f, kLadderCrewX=1.84f, kLadderCrewZ=-2.40f;
using IsekaiCastleBattle::kLadderCrewSlots;
inline constexpr float kBreachX = -9.30f, kBreachWidth = 3.80f;
inline constexpr float kVerifiedBreachLaneOffset=.98f;
inline constexpr std::array<float,3> kVerifiedBreachLanes{-kVerifiedBreachLaneOffset,0.f,kVerifiedBreachLaneOffset};
inline constexpr float kFrontOuterZ = -2.85f, kFrontInnerZ = .85f;

inline constexpr std::array<std::array<float,2>,6> kFrontParapetSpans{{
	{{-32,-20.14f}},{{-17.86f,kBreachX-kBreachWidth*.5f}},
	{{kBreachX+kBreachWidth*.5f,-3.40f}},{{2.40f,17.86f}},{{20.14f,32}},{{-3.40f,2.40f}}
}};
inline constexpr float kFrontParapetHeight=.78f, kFrontParapetDepth=.31f;

inline constexpr std::array<Room, 3> kRooms{{
	{ "r-duty", {{-29,kCourtY,10},{-19,6.20f,18}}, {-19,kCourtY,14}, 2.0f },
	{ "r-store", {{19,kCourtY,5},{29,6.20f,13}}, {19,kCourtY,9}, 2.0f },
	{ "r-keep", {{-10,kCourtY,27},{5,7.40f,37}}, {-2.5f,kCourtY,27}, 2.8f },
}};

inline constexpr std::array<TowerApproach, 2> kClimbingRoutes{{
	{ "west-climb", {-19,kCourtY,-13.0f}, {-19,kCourtY,-6.40f}, {-19,kWallWalkY+.21f,-3.36f}, {-19,kWallWalkY,3.80f} },
	{ "east-climb", {19,kCourtY,-13.0f}, {19,kCourtY,-6.40f}, {19,kWallWalkY+.21f,-3.36f}, {19,kWallWalkY,3.80f} },
}};

// End traversal on the first usable wall walk behind the opening, not at
// clearExit on the far side of the wing. Footprint, not just center, remains
// on the deck; ordinary movement and combat own the rest of the run.
inline constexpr float kLadderUpperLandingZ=-1.55f;
inline constexpr Point LadderUpperLanding(std::size_t wing,float channelOffset) {
	return {kClimbingRoutes[wing].crest.x+channelOffset,kWallWalkY,kLadderUpperLandingZ};
}

// Shared authored volume table for static collision, mesh seating and open
// route tests. The closed gate is a different, round-owned object.
inline constexpr Bounds kGateOpening{{kGateX-kGateWidth*.5f,kCourtY,kFrontOuterZ},
	{kGateX+kGateWidth*.5f,kCourtY+kGateHeight,kFrontInnerZ}};
inline constexpr Bounds kBreachBay{{kBreachX-kBreachWidth*.5f,kCourtY,kFrontOuterZ},
	{kBreachX+kBreachWidth*.5f,kWallWalkY,kFrontInnerZ}};
inline constexpr std::array<Bounds, 9> kCurtainSolids{{
	{{-32,kCourtY,kFrontOuterZ},{kBreachBay.lower.x,kWallWalkY,kFrontInnerZ}},
	{{kGateOpening.upper.x,kCourtY,kFrontOuterZ},{32,kWallWalkY,kFrontInnerZ}},
	{{kGateOpening.lower.x,kGateOpening.upper.y,kFrontOuterZ},{kGateOpening.upper.x,kWallWalkY,kFrontInnerZ}},
	{{-32,kCourtY,kFrontInnerZ},{-30.4f,kWallWalkY,kNorthZ}},
	{{30.4f,kCourtY,kFrontInnerZ},{32,kWallWalkY,kNorthZ}},
	{{-32,kCourtY,kNorthZ},{32,kWallWalkY,41.0f}},
	// Landings extend inward at the climb exits; they do not fill the court.
	{{-22.5f,8.10f,kFrontInnerZ},{-11.5f,kWallWalkY,5.20f}},
	{{11.5f,8.10f,kFrontInnerZ},{22.5f,kWallWalkY,5.20f}},
	{{kBreachBay.upper.x,kCourtY,kFrontOuterZ},{kGateOpening.lower.x,kWallWalkY,kFrontInnerZ}},
}};

inline constexpr bool InField(float x, float z) {
	return x >= -kFieldHalfSpan && x <= kFieldHalfSpan && z >= -kFieldHalfSpan && z <= kFieldHalfSpan;
}
inline constexpr bool OwnsWorldPoint(float x, float z) {
	return InField(x-kWorldOriginX, z-kWorldOriginZ);
}
inline constexpr Point ToWorld(Point p) { return { p.x+kWorldOriginX, p.y, p.z+kWorldOriginZ }; }
inline constexpr float Blend(float a, float b, float v) { return a+(b-a)*v; }
inline constexpr float Smooth(float lo, float hi, float v) {
	const float p = v <= lo ? 0.f : v >= hi ? 1.f : (v-lo)/(hi-lo);
	return p*p*(3.f-2.f*p);
}
inline float AuthoredHeight(float x, float z) {
	const float edge = std::fabs(x);
	const float apron = kCourtY - 3.65f*(1.f-Smooth(-63.f,-31.f,z));
	const float sides = Smooth(32.f,65.f,edge);
	const float rear = Smooth(42.f,72.f,z);
	const float flankFold = (x < 0.f ? 3.4f : -5.4f) + 1.1f*std::sin(z*.118f) + .65f*std::cos((x+z)*.21f);
	const float background = 8.4f+2.7f*std::sin(x*.073f)+1.6f*std::cos(z*.22f+x*.07f);
	return Blend(apron+sides*flankFold, background, rear);
}

struct MaterialWeights { float grass, compactedTrack, exposedStone, courtSetts; };
inline float RoomApproachSetts(float x,float z) {
	// Short links off the yard to real door centers. These are vertex paint on
	// the common support, never extra paving blocks or collisions.
	const auto west=Smooth(-20.2f,-18.85f,x)*(1.f-Smooth(-14.5f,-12.f,x))*
		(1.f-Smooth(.92f,1.70f,std::fabs(z-kRooms[0].door.z)));
	const auto east=Smooth(12.f,14.5f,x)*(1.f-Smooth(18.85f,20.2f,x))*
		(1.f-Smooth(1.01f,1.82f,std::fabs(z-kRooms[1].door.z)));
	const auto north=Smooth(21.f,24.0f,z)*(1.f-Smooth(27.6f,29.f,z))*
		(1.f-Smooth(1.16f,2.02f,std::fabs(x-kRooms[2].door.x)));
	return (std::max)(west,(std::max)(east,north));
}
inline MaterialWeights SurfaceWeights(float x, float z) {
	const float roadCenter = Blend(-8.f,kGateX,Smooth(-48.f,-22.f,z));
	const float lane = (1.f-Smooth(2.50f,4.60f,std::fabs(x-roadCenter)))*(1.f-Smooth(3.f,12.f,z));
	const float apron = (1.f-Smooth(13.0f,16.0f,std::fabs(x)))*Smooth(-19.f,-13.f,z)*(1.f-Smooth(-5.f,-.8f,z));
	const float wheelUse=Smooth(-61.0f,-56.0f,z)*(1.f-Smooth(-7.0f,-4.2f,z));
	float workTrail=0.f;
	for (float axis : {kRamLaneX,kClimbingRoutes[0].foot.x,kClimbingRoutes[1].foot.x}) {
		const auto tracks=1.f-Smooth(.12f,.51f,std::fabs(std::fabs(x-axis)-.85f));
		workTrail=(std::max)(workTrail,.64f*wheelUse*tracks);
	}
	const float lower = (std::max)(lane+apron-lane*apron,workTrail)*(1.f-Smooth(-4.7f,-1.75f,z));
	const float baseCourt = (1.f-Smooth(15.f,18.7f,std::fabs(x)))*Smooth(-5.2f,-1.7f,z)*(1.f-Smooth(25.6f,29.f,z));
	const float court = (std::max)(baseCourt,RoomApproachSetts(x,z));
	const float stone = Smooth(33.f,54.f,std::fabs(x))*(.35f+.30f*std::sin((x+z)*.17f));
	return { (1.f-court)*(1.f-lower)*(1.f-stone), (1.f-court)*lower,
		(1.f-court)*(1.f-lower)*stone, court };
}

inline float SampleTerrainTriangle(float x, float z) {
	if (!InField(x,z)) return 0.f;
	const float fx = (x+kFieldHalfSpan)/kFieldSpacing, fz = (z+kFieldHalfSpan)/kFieldSpacing;
	const auto col = fx >= kTerrainResolution-1 ? kTerrainResolution-2 : static_cast<unsigned>(fx);
	const auto row = fz >= kTerrainResolution-1 ? kTerrainResolution-2 : static_cast<unsigned>(fz);
	const float x0 = col*kFieldSpacing-kFieldHalfSpan, z0 = row*kFieldSpacing-kFieldHalfSpan;
	const float h00 = AuthoredHeight(x0,z0), h10 = AuthoredHeight(x0+kFieldSpacing,z0);
	const float h01 = AuthoredHeight(x0,z0+kFieldSpacing), h11 = AuthoredHeight(x0+kFieldSpacing,z0+kFieldSpacing);
	const float u = fx-col, v = fz-row;
	// Engine-authored terrain uses 00->11, not bilinear interpolation.
	return u >= v ? h00 + (h10-h00)*u + (h11-h10)*v : h00+(h11-h01)*u+(h01-h00)*v;
}

inline constexpr float AttackerLaneX(Zone z) { return z == Zone::West ? -20.f : z == Zone::East ? 20.f : kGateX; }
inline constexpr float DefenderDeckX(Zone z) { return z == Zone::West ? -19.f : z == Zone::East ? 19.f : kGateX; }
inline constexpr float RamMusterColumn(unsigned column) {
	return column<4u ? kRamLaneX-kRamTrafficShoulderOffset-static_cast<float>(3u-column)*1.22f :
		kRamLaneX+kRamTrafficShoulderOffset+static_cast<float>(column-4u)*1.22f;
}
inline Point SpawnFeet(const Slot& s,bool cinderFromCamp=false) {
	const unsigned i = s.formationIndex;
	const float lane = AttackerLaneX(s.zone), deck = DefenderDeckX(s.zone);
	Point p{};
	switch (s.formation) {
	case Formation::AdvanceLine: p = { lane+(static_cast<float>(i%6)-2.5f)*1.58f,0,-38.f-(i/6)*1.64f }; break;
	case Formation::CoverLine: p = { lane+(static_cast<float>(i)-3.5f)*1.20f,0,-50.f }; break;
	case Formation::EngineDetail: p = s.side == IsekaiCastleBattle::Side::Attackers
		? Point{ lane+(static_cast<float>(i)-1.5f)*1.42f,0,-33.3f }
		: Point{ deck+(static_cast<float>(i)-1.5f)*1.26f,kWallWalkY,.39f };
		if (s.side==IsekaiCastleBattle::Side::Attackers) {
			if (s.zone==Zone::Gate && i==IsekaiCastleBattle::kRamCrewSlot) p={kRamLaneX,0,kRamCampZ+kRamMarchCrewOffsetZ};
			else if (s.zone==Zone::West || s.zone==Zone::East) {
				const auto wing=s.zone==Zone::West ? 0u : 1u;
				for (unsigned seat=0;seat<2;++seat) if (i==kLadderCrewSlots[wing][seat])
					p={kClimbingRoutes[wing].foot.x+(seat ? kLadderCrewX : -kLadderCrewX),0,kLadderCampZ+kLadderCrewZ};
			}
		}
		break;
	case Formation::WallWalk: p = { deck+(static_cast<float>(i)-5.5f)*1.18f,kWallWalkY,-2.12f }; break;
	case Formation::WallGuard: p = { deck+(static_cast<float>(i)-3.5f)*1.42f,kWallWalkY,-.78f }; break;
	case Formation::CourtReserve: p = { (static_cast<float>(i%8)-3.5f)*1.55f,0,12.f+(i/8)*1.76f }; break;
	}
	if (s.side==IsekaiCastleBattle::Side::Attackers && s.zone==Zone::Gate) {
		if (s.formation==Formation::AdvanceLine) p.x=RamMusterColumn(i%6u);
		if (s.formation==Formation::CoverLine) {
			// Gate bows already serve the western cover posts. Deploy them on
			// that bank instead of making the company cross its own ram lane.
			p.x=kRamLaneX-kRamTrafficShoulderOffset-static_cast<float>(7u-i)*1.24f;
		}
		if (s.formation==Formation::EngineDetail && i!=1u && std::fabs(p.x-kRamLaneX)<kRamTrafficShoulderOffset)
			p.x=kRamLaneX+(p.x<kRamLaneX ? -1.f : 1.f)*kRamTrafficShoulderOffset;
		if (cinderFromCamp) {
			if (s.formation==Formation::EngineDetail && i==IsekaiCastleBattle::kArcCrewSlot)
				p={kCinderTrackX,0,kCinderCampZ+kCinderTowOffsetZ};
			else if ((s.formation==Formation::AdvanceLine || s.formation==Formation::EngineDetail) && p.x>kRamLaneX)
				p.x+=kCinderRightBankShift;
		}
	}
	if (p.y != kWallWalkY) p.y = SampleTerrainTriangle(p.x,p.z);
	return p;
}
}

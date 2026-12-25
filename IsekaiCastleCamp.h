#pragma once

#include "IsekaiCastleMapLayout.h"

namespace IsekaiCastleMap {

inline constexpr const char* kCampArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakCamp20261126/cloudbreak_camp.glb";
inline constexpr const char* kHighridgeCampArt =
	"Res/IsekaiSandbox/AssetCandidates/HighridgeCamp20261127/highridge_camp.glb";
inline constexpr float kCampZ=-64.f;
inline Point CampBase() { return {0.f,SampleTerrainTriangle(0.f,kCampZ),kCampZ}; }

struct CampPart { const char* name; Bounds local; };
// Same metre-space model as the asset. Sealed storage is solid; the open
// repair shed has no enclosing box. Legs, worktable and the ridge beam
// are independent, with the same natural terrain on both sides.
inline constexpr std::array<CampPart,7> kCampSolids{{
	{"Storage",{{-13.40f,-.05f,-2.68f},{-9.60f,1.97f,1.68f}}},
	{"Shed.Post.NW",{{9.445f,-.05f,1.715f},{9.595f,2.49f,1.865f}}},
	{"Shed.Post.NE",{{13.405f,-.05f,1.715f},{13.555f,2.49f,1.865f}}},
	{"Shed.Post.SW",{{9.445f,-.05f,-1.865f},{9.595f,2.49f,-1.715f}}},
	{"Shed.Post.SE",{{13.405f,-.05f,-1.865f},{13.555f,2.49f,-1.715f}}},
	{"Shed.Bench",{{9.80f,-.05f,-1.41f},{10.63f,.91f,.46f}}},
	{"Shed.Ridge",{{11.43f,2.83f,-2.02f},{11.57f,2.96f,2.02f}}},
}};

inline constexpr CampPart kHighridgeCampSupplySolids[]{
#define HIGHRIDGE_CAMP_PART(id,ax,ay,az,bx,by,bz) {#id,{{ax##f,ay##f,az##f},{bx##f,by##f,bz##f}}},
#include "IsekaiHighridgeCampParts.inl"
#undef HIGHRIDGE_CAMP_PART
};

struct CampWalkLeg { Point from,to; float width; };
inline constexpr Point kCampWalkWestRear{-15.65f,0,-68.60f};
inline constexpr Point kCampWalkWestBend{-15.65f,0,kCampZ+4.58f};
inline constexpr Point kCampWalkSupplyExit{-8.f,0,kCampZ+4.58f};
inline constexpr Point kCampWalkEastRear{11.78f,0,-68.60f};
inline constexpr CampWalkLeg kHighridgeCampWalks[]{
	{kCampWalkWestRear,kCampWalkEastRear,2.4f},
	{kCampWalkWestRear,kCampWalkWestBend,2.2f},
	{kCampWalkWestBend,kCampWalkSupplyExit,2.4f},
	{kCampWalkSupplyExit,{-8.f,0,-51.65f},2.2f},
	{kCampWalkEastRear,{11.78f,0,-48.f},2.0f}
};

inline Bounds CampSolidBounds(const CampPart& part) {
	const auto base=CampBase();
	const auto at=[base](Point p) { return Point{base.x+p.x,base.y+p.y,base.z+p.z}; };
	return {at(part.local.lower),at(part.local.upper)};
}

}

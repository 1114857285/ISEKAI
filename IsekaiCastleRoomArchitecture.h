#pragma once

#include "IsekaiCastleInterior.h"

#include <array>
#include <cstddef>

namespace IsekaiCastleRoomArchitecture {
using namespace IsekaiCastleMap;

// Both the visible shell and the native axis-aligned collision recipe use
// these parts. Native roof boxes aren't a bounding hull for a steeper mesh.
enum class Kind { Stone, Wood, Slate, Clay, Header, Floor };
struct Part { const char* id; Bounds bounds; Kind kind; bool solid; };
struct Shell {
	std::array<Part,40> parts{};
	std::size_t count=0;
	Point anchor{};
};
struct Art {
	const char* path;
	const char* label;
	unsigned courses;
	float overhang;
	float risePerCourse;
	float insetPerCourse;
	bool ridgeAlongX;
	Kind tile;
};
inline constexpr std::array<Art,kRooms.size()> kArt{{
	{"Res/IsekaiSandbox/AssetCandidates/CloudbreakCourt20261125/cloudbreak-duty.glb",
		"Cloudbreak.Duty.Shell",7,.36f,.238f,.48f,true,Kind::Slate},
	{"Res/IsekaiSandbox/AssetCandidates/CloudbreakCourt20261125/cloudbreak-store.glb",
		"Cloudbreak.Store.Shell",6,.42f,.188f,.68f,false,Kind::Clay},
	{"Res/IsekaiSandbox/AssetCandidates/CloudbreakCourt20261125/cloudbreak-keep.glb",
		"Cloudbreak.Keep.Shell",9,.39f,.265f,.53f,true,Kind::Slate},
}};
inline constexpr float kWallHalfThickness=.22f, kDoorHeight=2.62f;
inline constexpr auto kHighridgeDutyArt=[] {
	auto art=kArt[IsekaiCastleInterior::kDuty];
	art.path="Res/IsekaiSandbox/AssetCandidates/HighridgeDuty20261127/highridge-duty.glb";
	art.label="Highridge.Duty.ThroughPassage";
	return art;
}();
inline constexpr auto kHighridgeStoreArt=[] {
	auto art=kArt[IsekaiCastleInterior::kStore];
	art.path="Res/IsekaiSandbox/AssetCandidates/HighridgeStore20261127/highridge-store.glb";
	art.label="Highridge.Store.ThroughPassage";
	return art;
}();
inline constexpr auto kHighridgeKeepArt=[] {
	auto art=kArt[IsekaiCastleInterior::kKeep];
	art.path="Res/IsekaiSandbox/AssetCandidates/HighridgeKeep20261127/highridge-keep.glb";
	art.label="Highridge.Keep.ServicePassage";
	return art;
}();
constexpr const Art& AssetFor(std::size_t index,bool highridge) {
	if (highridge && index==IsekaiCastleInterior::kDuty) return kHighridgeDutyArt;
	if (highridge && index==IsekaiCastleInterior::kStore) return kHighridgeStoreArt;
	if (highridge && index==IsekaiCastleInterior::kKeep) return kHighridgeKeepArt;
	return kArt[index];
}

constexpr Bounds At(Point p,Bounds b) {
	return {{p.x+b.lower.x,p.y+b.lower.y,p.z+b.lower.z},{p.x+b.upper.x,p.y+b.upper.y,p.z+b.upper.z}};
}

constexpr Shell Describe(std::size_t index,bool highridge=false) {
	const auto& room=kRooms[index];
	const auto& art=AssetFor(index,highridge);
	const auto a=room.inside.lower,b=room.inside.upper;
	const float w=b.x-a.x,h=b.y-a.y,d=b.z-a.z;
	const float dx=room.door.x-a.x,dz=room.door.z-a.z,doorHalf=room.width*.5f;
	const float t=kWallHalfThickness;
	Shell out{};
	out.anchor=a;
	const auto put=[&](const char* id,Bounds bounds,Kind kind,bool solid=true) {
		out.parts[out.count++]={id,bounds,kind,solid};
	};
	const auto side=[&](float x,const char* name) {
		if (dx!=x) {
			put(name,{{x-t,0,0},{x+t,h,d}},Kind::Stone);
		} else {
			put("DoorFlankSouth",{{x-t,0,0},{x+t,h,dz-doorHalf}},Kind::Stone);
			put("DoorFlankNorth",{{x-t,0,dz+doorHalf},{x+t,h,d}},Kind::Stone);
			put("DoorLintel",{{x-t,kDoorHeight,dz-doorHalf},{x+t,h,dz+doorHalf}},Kind::Header);
		}
	};
	side(0,"WallWest");
	side(w,"WallEast");
	if (const auto* exit=highridge ? IsekaiCastleInterior::HighridgeNorthExit(index) : nullptr) {
		const float n=exit->door.x-a.x;
		const float half=exit->width*.5f;
		put("DoorFlankWestNorth",{{0,0,d-t},{n-half,h,d+t}},Kind::Stone);
		put("DoorFlankEastNorth",{{n+half,0,d-t},{w,h,d+t}},Kind::Stone);
		put("DoorLintelNorth",{{n-half,kDoorHeight,d-t},{n+half,h,d+t}},Kind::Header);
	} else put("WallNorth",{{0,0,d-t},{w,h,d+t}},Kind::Stone);
	if (dz==0) {
		put("DoorFlankWest",{{0,0,-t},{dx-doorHalf,h,t}},Kind::Stone);
		put("DoorFlankEast",{{dx+doorHalf,0,-t},{w,h,t}},Kind::Stone);
		put("DoorLintel",{{dx-doorHalf,kDoorHeight,-t},{dx+doorHalf,h,t}},Kind::Header);
	} else if (highridge && index==IsekaiCastleInterior::kDuty) {
		const float south=IsekaiCastleInterior::kHighridgeDutySouthDoor.x-a.x;
		const float half=IsekaiCastleInterior::kHighridgeDutySouthWidth*.5f;
		put("DoorFlankWestSouth",{{0,0,-t},{south-half,h,t}},Kind::Stone);
		put("DoorFlankEastSouth",{{south+half,0,-t},{w,h,t}},Kind::Stone);
		put("DoorLintelSouth",{{south-half,kDoorHeight,-t},{south+half,h,t}},Kind::Header);
	} else {
		put("WallSouth",{{0,0,-t},{w,h,t}},Kind::Stone);
	}
	put("FloorFinish",{{.22f,.004f,.22f},{w-.22f,.016f,d-.22f}},Kind::Floor,false);
	// Actual eave volume, joists below it and stacked roof courses above it.
	// This readable cut-slate profile is stood up by real solids, not painted
	// beneath an oversized invisible rectangular roof.
	float y=h;
	put("EaveFascia",{{-art.overhang,y,-art.overhang},{w+art.overhang,y+.13f,d+art.overhang}},Kind::Wood);
	y+=.13f;
	for (unsigned tier=0;tier<art.courses;++tier) {
		const float step=art.insetPerCourse*tier;
		const float insetX=art.ridgeAlongX ? .038f*tier : step;
		const float insetZ=art.ridgeAlongX ? step : .038f*tier;
		put("RoofCourse",{{insetX-art.overhang,y,insetZ-art.overhang},
			{w+art.overhang-insetX,y+art.risePerCourse,d+art.overhang-insetZ}},art.tile);
		y+=art.risePerCourse;
	}
	for (unsigned beam=0;beam<3;++beam) {
		const float x=w*(beam+1)*.25f;
		put("RoofTie",{{x-.083f,h-.24f,.18f},{x+.083f,h,d-.18f}},Kind::Wood);
	}
	if (index==0) {
		// The stack is in the scale and XZ footprint of the existing hearth.
		// It starts inside the roof so no suspended chimney bottom is visible.
		const auto hearth=IsekaiCastleInterior::kProps[0].base;
		const float x=hearth.x-a.x,z=hearth.z-a.z;
		put("HearthStack",{{x-.35f,h+.10f,z-.33f},{x+.35f,y+.62f,z+.33f}},Kind::Stone);
		put("HearthCoping",{{x-.41f,y+.62f,z-.40f},{x+.41f,y+.78f,z+.40f}},Kind::Slate);
	}
	return out;
}

constexpr bool Complete() {
	for (std::size_t i=0;i<kRooms.size();++i) {
		const auto& room=kRooms[i];
		const auto roof=Describe(i);
		if (roof.count<12 || roof.count>=roof.parts.size() || room.width<1.60f) return false;
		for (std::size_t j=0;j<roof.count;++j) {
			const auto& p=roof.parts[j];
			const auto& b=p.bounds;
			if (!p.id || !(b.upper.x>b.lower.x && b.upper.y>b.lower.y && b.upper.z>b.lower.z)) return false;
			if (p.kind==Kind::Floor ? p.solid : !p.solid) return false;
			for (const float offset:{-.38f,0.f,.38f}) {
				const auto passage=IsekaiCastleInterior::RoomPassage(room,offset);
				const auto f=passage.outside,t=passage.inside;
				const auto min=[](float a,float b) { return a<b ? a : b; };
				const auto max=[](float a,float b) { return a>b ? a : b; };
				const Bounds clear{{min(f.x,t.x)-.39f,kCourtY,min(f.z,t.z)-.39f},
					{max(f.x,t.x)+.39f,kCourtY+kPlayerMeters+.04f,max(f.z,t.z)+.39f}};
				if (p.solid && IsekaiCastleInterior::Intersects(At(roof.anchor,b),clear)) return false;
			}
		}
	}
	return true;
}
static_assert(Complete(),"All three separate shells must retain native room entry clearance");
}

#pragma once

#include "IsekaiCastleMapLayout.h"

#include <array>
#include <cstddef>

// Original project GLBs, measured in imported metre units. One source table
// drives static placement and the small set of solid furniture envelopes.
namespace IsekaiCastleInterior {
using IsekaiCastleMap::Point;
using IsekaiCastleMap::Bounds;
inline constexpr std::size_t NoRoom=3;
enum class Art : std::size_t { Bench, Rack, Chest, Lamp, CommandTable, Crib, Hearth, Count };

struct Asset {
	const char* path;
	Point halfFootprint;
	float height;
};
inline constexpr std::array<Asset,static_cast<std::size_t>(Art::Count)> kAssets{{
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/warm-room-bench.glb",{.790f,0,.212f},.512f},
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/split-oak-tool-rack.glb",{.710f,0,.333f},1.471f},
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/pegged-travel-chest.glb",{.390f,0,.258f},.466f},
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/shuttered-oil-lamp.glb",{.113f,0,.113f},.394f},
	{"Res/IsekaiSandbox/AssetCandidates/CloudbreakCommandHall20261126/cloudbreak_command_table.glb",{.910f,0,.396f},1.084f},
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Town/workshop-nested-cargo-crib.glb",{.505f,0,.335f},.504f},
	{"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Town/workshop-masonry-hearth.glb",{.810f,0,.514f},2.381f},
}};
struct Prop {
	const char* id;
	Art model;
	Point base;
	unsigned turn; // 90-degree steps, so the hull needs no OBB approximation.
	std::size_t room;
	bool solid;
};
inline constexpr float kFloor=IsekaiCastleMap::kCourtY+.016f;
inline constexpr std::array<Prop,15> kProps{{
	{"Cloudbreak.Duty.Hearth", Art::Hearth,{-27.75f,kFloor,13.95f},1,0,true},
	{"Cloudbreak.Duty.BenchSouth", Art::Bench,{-25.35f,kFloor,11.00f},0,0,true},
	{"Cloudbreak.Duty.BenchNorth", Art::Bench,{-25.55f,kFloor,17.11f},2,0,true},
	{"Cloudbreak.Duty.Chest", Art::Chest,{-27.64f,kFloor,16.35f},1,0,true},
	{"Cloudbreak.Duty.Lamp", Art::Lamp,{-27.64f,kFloor+.466f,16.35f},1,0,false},
	{"Cloudbreak.Store.RackWest", Art::Rack,{22.30f,kFloor,12.31f},2,1,true},
	{"Cloudbreak.Store.RackEast", Art::Rack,{25.44f,kFloor,12.28f},2,1,true},
	{"Cloudbreak.Store.Crib", Art::Crib,{27.65f,kFloor,10.47f},3,1,true},
	{"Cloudbreak.Store.Chest", Art::Chest,{26.45f,kFloor,6.07f},0,1,true},
	{"Cloudbreak.Store.Lamp", Art::Lamp,{26.45f,kFloor+.466f,6.07f},0,1,false},
	{"Cloudbreak.Keep.CommandTable", Art::CommandTable,{-2.44f,kFloor,34.95f},0,2,true},
	{"Cloudbreak.Keep.BenchWest", Art::Bench,{-8.45f,kFloor,32.23f},1,2,true},
	{"Cloudbreak.Keep.BenchEast", Art::Bench,{3.46f,kFloor,33.17f},3,2,true},
	{"Cloudbreak.Keep.MapChest", Art::Chest,{-.12f,kFloor,35.79f},2,2,true},
	{"Cloudbreak.Keep.Lamp", Art::Lamp,{-.12f,kFloor+.466f,35.79f},2,2,false},
}};
inline constexpr std::size_t kDuty=0,kStore=1,kKeep=2;
inline constexpr Point kHighridgeDutySouthDoor{-22.80f,IsekaiCastleMap::kCourtY,
	IsekaiCastleMap::kRooms[kDuty].inside.lower.z};
inline constexpr float kHighridgeDutySouthWidth=2.20f;
inline constexpr char kHighridgeDutySouthLabel[]="Highridge.Duty.SouthEntry";
inline constexpr Point kHighridgeStoreNorthDoor{24.f,IsekaiCastleMap::kCourtY,
	IsekaiCastleMap::kRooms[kStore].inside.upper.z};
inline constexpr float kHighridgeStoreNorthWidth=2.40f;
inline constexpr Point kHighridgeKeepNorthDoor{1.90f,IsekaiCastleMap::kCourtY,
	IsekaiCastleMap::kRooms[kKeep].inside.upper.z};
inline constexpr float kHighridgeKeepNorthWidth=2.10f;
struct NorthExit { std::size_t room; Point door; float width,insideZ; const char* label; };
inline constexpr std::array<NorthExit,2> kHighridgeNorthExits{{
	{kStore,kHighridgeStoreNorthDoor,kHighridgeStoreNorthWidth,9.f,"Highridge.Store.NorthExit"},
	{kKeep,kHighridgeKeepNorthDoor,kHighridgeKeepNorthWidth,32.f,"Highridge.Keep.NorthExit"},
}};
constexpr const NorthExit* HighridgeNorthExit(std::size_t room) {
	for (const auto& exit:kHighridgeNorthExits) if (exit.room==room) return &exit;
	return nullptr;
}
inline constexpr auto kHighridgeProps=[] {
	auto props=kProps;
	for (auto& prop:props) {
		if (prop.room!=kStore || prop.model!=Art::Rack) continue;
		prop.base.x=prop.base.x<kHighridgeStoreNorthDoor.x ? 21.70f : 26.70f;
	}
	return props;
}();
constexpr const auto& Props(bool highridge) { return highridge ? kHighridgeProps : kProps; }

constexpr const Asset& Model(Art id) { return kAssets[static_cast<std::size_t>(id)]; }
constexpr Bounds Footprint(const Prop& prop) {
	const auto a=Model(prop.model);
	const float x=(prop.turn%2) ? a.halfFootprint.z : a.halfFootprint.x;
	const float z=(prop.turn%2) ? a.halfFootprint.x : a.halfFootprint.z;
	return {{prop.base.x-x,prop.base.y,prop.base.z-z},{prop.base.x+x,prop.base.y+a.height,prop.base.z+z}};
}

// A two-way normal entry and full-depth interior approach is kept clear on
// each room's door axis. The normal feet point stays on the common terrain.
struct Passage { Point outside, inside; };
constexpr Passage HighridgeDutySouthPassage(float offset) {
	auto a=kHighridgeDutySouthDoor,b=a;
	a.x+=offset; b.x+=offset;
	a.z-=1.20f; b.z=14.20f;
	return {a,b};
}
constexpr Passage HighridgeNorthPassage(const NorthExit& exit,float offset) {
	auto a=exit.door,b=a;
	a.x+=offset; b.x+=offset;
	a.z+=1.20f; b.z=exit.insideZ;
	return {a,b};
}
constexpr Passage HighridgeStoreNorthPassage(float offset) { return HighridgeNorthPassage(kHighridgeNorthExits[0],offset); }
constexpr Passage RoomPassage(const IsekaiCastleMap::Room& room, float offset) {
	using namespace IsekaiCastleMap;
	const auto a=room.inside.lower, b=room.inside.upper;
	if (room.door.z==a.z)
		return {{room.door.x+offset,kCourtY,a.z-1.20f},{room.door.x+offset,kCourtY,a.z+5.0f}};
	const float sign=room.door.x==a.x ? 1.f : -1.f;
	return {{room.door.x-1.20f*sign,kCourtY,room.door.z+offset},
		{(a.x+b.x)*.5f,kCourtY,room.door.z+offset}};
}

constexpr bool Contains(const Bounds& a,const Bounds& b,float inset) {
	return b.lower.x>=a.lower.x+inset && b.upper.x<=a.upper.x-inset &&
		b.lower.y>=a.lower.y && b.upper.y<=a.upper.y-inset &&
		b.lower.z>=a.lower.z+inset && b.upper.z<=a.upper.z-inset;
}
constexpr bool Intersects(const Bounds& a,const Bounds& b) {
	return a.lower.x<b.upper.x && a.upper.x>b.lower.x && a.lower.y<b.upper.y &&
		a.upper.y>b.lower.y && a.lower.z<b.upper.z && a.upper.z>b.lower.z;
}
constexpr bool Validate(bool highridge=false) {
	using namespace IsekaiCastleMap;
	constexpr float capsulePlusEdge=.39f;
	const auto& props=Props(highridge);
	const auto clear=[&](Bounds box,Passage lane) {
		const auto p=lane.outside,q=lane.inside;
		return !Intersects(box,{{(p.x<q.x?p.x:q.x)-capsulePlusEdge,kCourtY,(p.z<q.z?p.z:q.z)-capsulePlusEdge},
			{(p.x>q.x?p.x:q.x)+capsulePlusEdge,kCourtY+kPlayerMeters,(p.z>q.z?p.z:q.z)+capsulePlusEdge}});
	};
	for (std::size_t i=0;i<props.size();++i) {
		const auto& prop=props[i];
		const auto box=Footprint(prop);
		if (prop.room>=kRooms.size() || prop.turn>3 || !Contains(kRooms[prop.room].inside,box,.26f)) return false;
		if (!prop.solid) {
			bool seated=false;
			for (const auto& base:props) {
				if (!base.solid || base.room!=prop.room) continue;
				const auto support=Footprint(base);
				if (box.lower.y==support.upper.y && box.lower.x>=support.lower.x && box.upper.x<=support.upper.x &&
					box.lower.z>=support.lower.z && box.upper.z<=support.upper.z) seated=true;
			}
			if (!seated) return false;
			continue;
		}
		for (std::size_t j=0;j<i;++j) if (props[j].solid && Intersects(box,Footprint(props[j]))) return false;
		for (const float lateral:{-.38f,0.f,.38f}) {
			if (!clear(box,RoomPassage(kRooms[prop.room],lateral))) return false;
		}
		if (const auto* exit=highridge ? HighridgeNorthExit(prop.room) : nullptr)
			for (const float lateral:{-.55f,0.f,.55f})
				if (!clear(box,HighridgeNorthPassage(*exit,lateral))) return false;
		if (highridge && prop.room==kDuty)
			for (const float lateral:{-.55f,0.f,.55f})
				if (!clear(box,HighridgeDutySouthPassage(lateral))) return false;
	}
	return true;
}
static_assert(Validate(),"Furnished castle rooms must retain real door access and seated props");
static_assert(Validate(true),"Highridge rear exits must stay clear of furnished geometry");
}

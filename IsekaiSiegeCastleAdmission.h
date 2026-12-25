#pragma once

#include "IsekaiSiegeTestMaps.h"
#include "IsekaiWorldUnits.h"
#include "PhysicsWorld.h"

// Specialize only the map's published geometry check. Don't move actors or
// inject damage, orders, combat outcomes, or an SDK-native attestation here.
namespace IsekaiSiegeCastleAdmission {
struct Observation {
	unsigned probes=0,passed=0;
	const char* firstFailure=nullptr;
	std::uint64_t firstOwner=0;
	void Record(bool okay,const char* site,std::uint64_t owner) {
		++probes;
		if (okay) ++passed;
		else if (!firstFailure) { firstFailure=site; firstOwner=owner; }
	}
};

template<class OwnsGround>
Observation Inspect(PhysicsWorld& physics,OwnsGround&& ownsGround) {
	using namespace IsekaiSiegeCastleDetail;
	using IsekaiCastleMap::ToWorld;
	using IsekaiSiegeTestMaps::Map;
	using IsekaiSiegeTestMaps::TriangleHeight;
	Observation out{};
	PhysicsQueryFilter filter{};
	filter.includeCharacters=filter.includeTriggers=false;
	const auto supporting=[&](Point local,const char* site,bool terrain) {
		const auto at=ToWorld(local);
		PhysicsRaycastRequest ray{};
		ray.origin={at.x,at.y+.28f,at.z};
		ray.direction={0,-1,0};
		ray.maxDistance=.58f;
		ray.filter=filter;
		const auto hit=physics.Raycast(ray);
		out.Record(hit.hit && hit.role==PhysicsColliderRole::Ground && hit.normal.y>=.80f &&
			std::fabs(hit.position.y-at.y)<=.026f &&
			(terrain ? hit.ownerKey==IsekaiCastleMap::kTerrainOwner : ownsGround(hit.ownerKey)),
			site,hit.ownerKey);
	};
	for (const auto& site:kSites) {
		for (std::size_t i=0;i<site.doorCount;++i) {
			const auto door=site.doors[i];
			auto outside=DoorPoint(site,door,-1.09f);
			const auto inside=DoorPoint(site,door,1.15f);
			outside.y=TriangleHeight(Map::Castle,outside.x,outside.z);
			supporting(outside,site.name,true);
			supporting(inside,site.name,false);
			for (const bool leaving:{false,true}) {
				auto a=ToWorld(leaving ? inside : outside), b=ToWorld(leaving ? outside : inside);
				constexpr float h=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
				constexpr float r=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
				// Check the unobstructed throat at one physical height
				// above its measured support; this sweep is not traversal.
				const float topFloor=std::max(a.y,b.y);
				const auto hit=physics.SweepCapsule({a.x,topFloor+h*.5f+.08f,a.z},r,h,
					{b.x-a.x,0,b.z-a.z},filter,.035f);
				out.Record(!hit.hit && !hit.startPenetrating,site.name,hit.ownerKey);
			}
			// A clear opening could also be an entirely missing wall.
			// Sample the jamb at standing height, away from the aperture.
			auto jamb=door;
			jamb.axis+=door.width*.5f+.44f;
			const auto a=ToWorld(DoorPoint(site,jamb,-.45f));
			const auto b=ToWorld(DoorPoint(site,jamb,.60f));
			PhysicsRaycastRequest ray{};
			ray.origin={a.x,a.y+1.07f,a.z};
			ray.direction={(b.x-a.x)/1.05f,0,(b.z-a.z)/1.05f};
			ray.maxDistance=1.05f;
			ray.filter=filter;
			const auto hit=physics.Raycast(ray);
			out.Record(hit.hit && hit.role==PhysicsColliderRole::Wall && hit.ownerKey!=0 &&
				std::fabs(hit.distance-.45f)<=.034f,site.name,hit.ownerKey);
		}
	}
	for (const auto stair:kStairs) {
		const auto grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
		const auto label=stair.side<0 ? "highridge_west_stair" : "highridge_east_stair";
		ForEachTread(stair,grade,[&](unsigned index,Bounds b) {
			if (index==1 || index==kStairTreads/2 || index==kStairTreads-1)
				supporting({(b.lower.x+b.upper.x)*.5f,b.upper.y,stair.z},label,false);
		});
		supporting({stair.side*(kStairDeckJoint+.75f),IsekaiCastleMap::kWallWalkY,stair.z},label,false);
	}
	return out;
}
}

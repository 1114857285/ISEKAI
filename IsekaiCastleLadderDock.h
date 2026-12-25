#pragma once

#include "IsekaiCastleLadder.h"
#include "IsekaiCastleLadderApproach.h"
#include "IsekaiCastleSceneGeometry.h"
#include "IsekaiWorldUnits.h"

namespace IsekaiCastleMap {
struct LadderDockReceipt {
	IsekaiCastleLadder::LinkSpec spec;
	IsekaiCastleLadder::GeometryReceipt observation;
	const char* firstFailure = nullptr;
	std::uint64_t blockerOwner = 0;
	bool Passed() const { return !firstFailure && IsekaiCastleLadder::detail::Validated(spec, observation); }
};

// Inspect a future site without publishing a TraversalLink or pretending the
// equipment has reached it. The actual dock repeats these measurements.
inline LadderDockReceipt InspectLadderSite(const EcsWorld& world, PhysicsWorld& physics, const Geometry& geometry,
	unsigned lane, IsekaiCastleLadder::RouteKey key, std::uint64_t nativeStep) {
	using namespace IsekaiCastleLadder;
	LadderDockReceipt out{};
	if (lane >= kClimbingRoutes.size() || !key.Valid() || !nativeStep || !geometry.Mounted() || !physics.IsQueryAvailable()) {
		out.firstFailure = "ladder_dock_not_ready"; return out;
	}
	const auto& route = kClimbingRoutes[lane];
	const auto worldFeet = [&](IsekaiCastleMap::Point p, float dx) -> IsekaiCastleLadder::Point {
		const auto at = ToWorld({p.x+dx,p.y,p.z});
		return {at.x,at.y,at.z};
	};
	constexpr float radius = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float height = IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
	constexpr float skin = .035f;
	out.spec.key = out.observation.key = key;
	out.spec.capsuleRadius = out.observation.radius = radius;
	out.spec.capsuleHeight = out.observation.height = height;
	out.spec.skin = out.observation.skin = skin;
	out.spec.channelCount = 2;
	out.observation.physicsStep = nativeStep;
	const auto support = [&](IsekaiCastleLadder::Point p) {
		PhysicsRaycastRequest down{};
		down.origin = {p.x,p.y+.22f,p.z};
		down.maxDistance = .45f;
		down.filter.includeTriggers = down.filter.includeCharacters = false;
		return physics.Raycast(down);
	};
	const auto supported = [](const PhysicsRaycastHit& hit, float y) {
		return hit.hit && hit.role == PhysicsColliderRole::Ground && hit.normal.y >= .78f && std::fabs(hit.position.y-y) <= .024f;
	};
	const auto owned = [&](std::uint64_t owner) {
		for (const auto root : geometry.OwnedCollisionRoots()) if (owner == root.id && world.IsAlive(root)) return true;
		return false;
	};
	const auto clear = [&](IsekaiCastleLadder::Point from, IsekaiCastleLadder::Point to) {
		PhysicsQueryFilter filter{};
		filter.includeTriggers = filter.includeCharacters = false;
		const auto result = physics.SweepCapsule({from.x,from.y+height*.5f+.045f,from.z},radius,height,
			{to.x-from.x,to.y-from.y,to.z-from.z},filter,skin);
		if (result.hit || result.startPenetrating) {
			if (!out.blockerOwner) out.blockerOwner = result.ownerKey;
			return false;
		}
		return true;
	};
	for (std::size_t i=0; i<out.spec.channelCount; ++i) {
		// Two 0.34 m actors, a 0.035 m skin on each, and the signed
		// separation margin require 1.05 m between channel centers.
		const float dx = i ? .55f : -.55f;
		const auto lower = worldFeet({route.foot.x,route.foot.y,route.foot.z-kLadderLowerLandingSetback},dx);
		const auto foot=worldFeet(route.foot,dx), crest=worldFeet(route.crest,dx);
		const auto finish=worldFeet(LadderUpperLanding(lane,dx),0.f);
		out.spec.channels[i] = {lower,foot,crest,finish};
		auto& channel = out.observation.channels[i];
		const auto floor = support(lower), deck = support(finish);
		channel.lowerSupport = supported(floor,lower.y) && floor.ownerKey == kTerrainOwner;
		channel.upperSupport = supported(deck,finish.y) && owned(deck.ownerKey) && (!i || deck.ownerKey == out.spec.upperOwner);
		if (!channel.lowerSupport || !channel.upperSupport) {
			out.firstFailure = "ladder_landing_support";
			out.blockerOwner = !channel.lowerSupport ? floor.ownerKey : deck.ownerKey;
			return out;
		}
		if (!i) {
			out.spec.lowerOwner = out.observation.lowerOwner = floor.ownerKey;
			out.spec.upperOwner = out.observation.upperOwner = deck.ownerKey;
		}
		channel.ascendClear = clear(lower,foot) && clear(foot,crest) && clear(crest,finish);
		channel.descendClear = clear(finish,crest) && clear(crest,foot) && clear(foot,lower);
		if (!channel.ascendClear || !channel.descendClear) { out.firstFailure = "ladder_capsule_corridor"; return out; }
	}
	if (!out.Passed()) out.firstFailure = "ladder_geometry_contract";
	return out;
}

inline LadderDockReceipt InspectLadderDock(const EcsWorld& world, PhysicsWorld& physics, const Geometry& geometry,
	unsigned lane, IsekaiCastleLadder::RouteKey key, std::uint64_t nativeStep) {
	LadderDockReceipt out{};
	if (lane >= kClimbingRoutes.size() || !key.Valid()) {
		out.firstFailure = "ladder_dock_not_ready"; return out;
	}
	const EcsEntity device{key.device.id,key.device.generation};
	const auto* pose = world.GetTransform(device);
	const auto* solid = world.GetCollider(device);
	if (!pose || !solid || !solid->enabled || solid->isTrigger) {
		out.firstFailure = "ladder_dock_missing_owned_device"; return out;
	}
	const auto expected = ToWorld(kClimbingRoutes[lane].foot);
	const auto& actual = pose->position;
	if (!std::isfinite(actual.x) || !std::isfinite(actual.y) || !std::isfinite(actual.z) ||
		std::fabs(actual.x-expected.x)>.09f || std::fabs(actual.y-expected.y)>.09f || std::fabs(actual.z-expected.z)>.09f) {
		out.firstFailure = "ladder_device_not_docked"; return out;
	}
	return InspectLadderSite(world,physics,geometry,lane,key,nativeStep);
}
}

#pragma once

#include "DebugRuntimeSettings.h"
#include <cstdint>
#include <string>
#include <string_view>

// A query world exists before its scene contents have been submitted.
// A stamp is recorded only by the owner after submitting those contents.
struct ScenePhysicsPublication {
	std::uint64_t world=0, physicsVisit=0, authoredVisit=0;

	constexpr bool Matches(ScenePhysicsPublication current) const {
		return world && physicsVisit && world==current.world &&
			physicsVisit==current.physicsVisit && authoredVisit==current.authoredVisit;
	}
};

enum class CampaignOverworldResidence { Unavailable, LegacyProjection, AuthoredScene };

// One backend instance belongs to one visit, even when its implementation and
// the destination's layer name happen to match a previous visit.
struct ScenePhysicsVisitState {
	std::string scene;
	std::uint64_t visit = 0;
	PhysicsBackendPreference preference = PhysicsBackendPreference::KinematicFallback;
	ScenePhysicsPublication published{};

	bool CanReuse(std::string_view destination, PhysicsBackendPreference requested,
		bool queryReady, bool force) const {
		return queryReady && !force && visit && scene == destination && preference == requested;
	}

	void BeginVisit(std::string_view destination, PhysicsBackendPreference requested) {
		scene.assign(destination);
		preference = requested;
		++visit;
		published = {};
	}

	void Retire() {
		scene.clear();
		preference = PhysicsBackendPreference::KinematicFallback;
		published = {};
	}

	ScenePhysicsPublication Current(std::uint64_t world, std::uint64_t authoredVisit) const {
		return {world, visit, authoredVisit};
	}

	bool PublishPrepared(ScenePhysicsPublication prepared, std::uint64_t liveWorld,
		std::uint64_t liveAuthoredVisit, bool queryReady) {
		if (!queryReady || scene.empty() || !prepared.Matches(Current(liveWorld,liveAuthoredVisit))) return false;
		published = prepared;
		return true;
	}

	bool CanReturnToOverworld(ScenePhysicsPublication current, bool queryReady, bool strategic,
		CampaignOverworldResidence residence) const {
		if (!queryReady || !strategic || scene != "OverworldMap" || !published.Matches(current) ||
			residence == CampaignOverworldResidence::Unavailable) return false;
		return residence == CampaignOverworldResidence::AuthoredScene ? current.authoredVisit != 0 :
			residence == CampaignOverworldResidence::LegacyProjection && current.authoredVisit == 0;
	}
};
